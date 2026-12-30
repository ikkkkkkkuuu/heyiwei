#pragma warning(disable : 6387 4715)

#include <Windows.h>
#include <clocale>
#include <chrono>
#include <cstring>
#include <thread>
#include <vector>

#include "CheatManager.hpp"

#include "Config.hpp"
#include "Hooks.hpp"
#include "Memory.hpp"
#include "stealth.hpp"
#include "diag.hpp"
#include "obf.hpp"

#include <string>

#include "SDK/GameState.hpp"
#include "SDK/CharacterDataStack.hpp"

static HMODULE g_self_module{ nullptr };

// Exported callback for SetWindowsHookEx injection. The loader resolves this
// export and installs a WH_GETMESSAGE hook on the game's window thread; the
// system maps this module into League of Legends.exe and calls this on every
// message retrieval, which is what triggers DllMain there.
extern "C" __declspec(dllexport) LRESULT CALLBACK SkinWinHook(int nCode, WPARAM wParam, LPARAM lParam) noexcept
{
	static bool logged{ false };
	if (!logged) {
		logged = true;
		diag::log("SkinWinHook called (nCode=%d)\n", nCode);
	}
	return ::CallNextHookEx(nullptr, nCode, wParam, lParam);
}

bool WINAPI HideThread(const HANDLE hThread) noexcept
{
	__try {
		using FnSetInformationThread = NTSTATUS(NTAPI*)(HANDLE ThreadHandle, UINT ThreadInformationClass, PVOID ThreadInformation, ULONG ThreadInformationLength);
		const auto NtSetInformationThread{ reinterpret_cast<FnSetInformationThread>(::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "NtSetInformationThread")) };

		if (!NtSetInformationThread)
			return false;

		if (const auto status{ NtSetInformationThread(hThread, 0x11u, nullptr, 0ul) }; status == 0x00000000)
			return true;
	} __except (TRUE) {
		return false;
	}
	return false;
}

// Temporary: if %TEMP%\sh_dump.flag exists, dump the game image (base..SizeOfImage)
// to %TEMP%\sh_dump.bin, laid out by RVA, for offline signature derivation.
static void dump_image_if_requested() noexcept
{
	wchar_t tmp[MAX_PATH]{};
	if (!::GetTempPathW(MAX_PATH, tmp))
		return;

	wchar_t flag[MAX_PATH]{};
	::lstrcpynW(flag, tmp, MAX_PATH);
	::lstrcatW(flag, L"sh_dump.flag");
	if (::GetFileAttributesW(flag) == INVALID_FILE_ATTRIBUTES)
		return;

	const auto base{ reinterpret_cast<std::uint8_t*>(::GetModuleHandleW(nullptr)) };
	const auto dos{ reinterpret_cast<PIMAGE_DOS_HEADER>(base) };
	const auto nt{ reinterpret_cast<PIMAGE_NT_HEADERS>(base + dos->e_lfanew) };
	const auto size{ nt->OptionalHeader.SizeOfImage };

	wchar_t out[MAX_PATH]{};
	::lstrcpynW(out, tmp, MAX_PATH);
	::lstrcatW(out, L"sh_dump.bin");
	const auto h{ ::CreateFileW(out, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) };
	if (h == INVALID_HANDLE_VALUE)
		return;

	std::vector<std::uint8_t> zeros(0x10000, 0);
	auto addr{ base };
	const auto end{ base + size };
	while (addr < end) {
		MEMORY_BASIC_INFORMATION mbi{};
		if (!::VirtualQuery(addr, &mbi, sizeof(mbi)))
			break;
		auto chunk_end{ static_cast<std::uint8_t*>(mbi.BaseAddress) + mbi.RegionSize };
		if (chunk_end > end)
			chunk_end = end;
		const auto len{ static_cast<DWORD>(chunk_end - addr) };
		const auto prot{ mbi.Protect & 0xFF };
		const bool readable{ mbi.State == MEM_COMMIT && (prot == PAGE_READONLY || prot == PAGE_READWRITE
			|| prot == PAGE_EXECUTE_READ || prot == PAGE_EXECUTE_READWRITE
			|| prot == PAGE_WRITECOPY || prot == PAGE_EXECUTE_WRITECOPY) };
		if (readable) {
			DWORD written{};
			::WriteFile(h, addr, len, &written, nullptr);
		} else {
			DWORD written{};
			auto remaining{ len };
			while (remaining > 0) {
				const auto step{ remaining > zeros.size() ? static_cast<DWORD>(zeros.size()) : remaining };
				::WriteFile(h, zeros.data(), step, &written, nullptr);
				remaining -= step;
			}
		}
		addr = chunk_end;
	}
	::CloseHandle(h);
	diag::log("image dumped size=0x%x\n", size);
}

static void dump_player_block_if_requested(const void* player) noexcept
{
	wchar_t tmp[MAX_PATH]{};
	if (!::GetTempPathW(MAX_PATH, tmp))
		return;

	wchar_t flag[MAX_PATH]{};
	::lstrcpynW(flag, tmp, MAX_PATH);
	::lstrcatW(flag, L"sh_dump.flag");
	if (::GetFileAttributesW(flag) == INVALID_FILE_ATTRIBUTES)
		return;

	constexpr SIZE_T kSize{ 0x4000 };
	std::vector<std::uint8_t> buf(kSize, 0);
	SIZE_T read{ 0 };
	if (!::ReadProcessMemory(::GetCurrentProcess(), player, buf.data(), kSize, &read) || read == 0)
		return;

	wchar_t out[MAX_PATH]{};
	::lstrcpynW(out, tmp, MAX_PATH);
	::lstrcatW(out, L"sh_block.bin");
	const auto h{ ::CreateFileW(out, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) };
	if (h == INVALID_HANDLE_VALUE)
		return;

	DWORD written{};
	::WriteFile(h, buf.data(), static_cast<DWORD>(read), &written, nullptr);
	::CloseHandle(h);
	diag::log("player block dumped %u bytes, player=%p\n", (unsigned)read, player);
}

__declspec(safebuffers) static void WINAPI DllAttach([[maybe_unused]] LPVOID lp) noexcept
{
	using namespace std::chrono_literals;

	diag::log("DllAttach thread start\n");
	dump_image_if_requested();
	cheatManager.start();
	if (HideThread(::GetCurrentThread()))
		cheatManager.logger->addLog("Thread Hidden!\n");

	diag::log("Search(gameClient) begin\n");
	cheatManager.memory->Search(true);
	diag::log("Search(gameClient) end, client=%p\n", (void*)cheatManager.memory->client);
	while (true) {
		std::this_thread::sleep_for(1s);

		if (!cheatManager.memory->client)
			cheatManager.memory->Search(true);
		else if (cheatManager.memory->client->get_game_state() == GGameState_s::Running)
			break;
	}
	cheatManager.logger->addLog("GameClient found!\n");
	diag::log("GameClient found, state=%d\n", cheatManager.memory->client ? (int)cheatManager.memory->client->get_game_state() : -1);

	std::this_thread::sleep_for(500ms);
	diag::log("Search(offsets) begin\n");
	cheatManager.memory->Search(false);
	diag::log("Search(offsets) end, player=%p\n", (void*)cheatManager.memory->localPlayer);
	if (cheatManager.memory->localPlayer) {
		CharacterDataStack::probe_layout(cheatManager.memory->localPlayer);
		dump_player_block_if_requested(cheatManager.memory->localPlayer);
	}
	diag::log("cds off=0x%llx base_skin off=0x%llx skin off=0x%llx\n",
		(unsigned long long)offsets::AIBaseCommon::CharacterDataStack,
		(unsigned long long)offsets::AIBaseCommon::CharacterDataStackBaseSkin,
		(unsigned long long)offsets::AIBaseCommon::CharacterDataStackSkin);
	// 16.24 CN: encrypted AIBaseCommon::SkinId field (from the skin handler disassembly).
	offsets::AIBaseCommon::SkinId = 0xbdc;
	offsets::encoding::SkinIdAdd = 0x7f6dda26;
	offsets::encoding::SkinIdXor = 0xf1963611;
	offsets::encoding::SkinIdRotate1 = 0x14;
	cheatManager.logger->addLog("All offsets found!\n");
	std::this_thread::sleep_for(500ms);

	cheatManager.config->init();
	const bool loaded = cheatManager.config->load();
	cheatManager.gui->is_open = cheatManager.config->isOpen;
	cheatManager.logger->addLog(loaded ? "CFG loaded!\n" : "No usable configuration, using defaults.\n");

	cheatManager.hooks->install();
	diag::log("hooks installed\n");

	// Everything is in place; drop our entry from the PEB module lists.
	stealth::unlink_module(g_self_module);
	diag::log("module unlinked\n");

	// Wipe the PE headers so image-heuristic scanners don't see MZ/PE.
	// Done last: .pdata based x64 unwind lookup needs the header, so any fatal
	// exception inside this module after this point will not unwind cleanly.
	if (g_self_module) {
		const auto base{ reinterpret_cast<std::uint8_t*>(g_self_module) };
		const auto dos{ reinterpret_cast<PIMAGE_DOS_HEADER>(base) };
		const auto nt{ reinterpret_cast<PIMAGE_NT_HEADERS>(base + dos->e_lfanew) };
		const auto size{ nt->OptionalHeader.SizeOfHeaders };
		DWORD old{};
		if (::VirtualProtect(base, size, PAGE_READWRITE, &old)) {
			::memset(base, 0, size);
			::VirtualProtect(base, size, old, &old);
		}
	}

	while (cheatManager.cheatState)
		std::this_thread::sleep_for(250ms);

	::ExitProcess(0u);
}

__declspec(safebuffers) static bool WINAPI spawn_attach_thread() noexcept
{
	using NtCreateThreadEx_t = NTSTATUS(NTAPI*)(PHANDLE, ACCESS_MASK, PVOID, HANDLE, PVOID, PVOID, ULONG, SIZE_T, SIZE_T, SIZE_T, PVOID*);
	using NtGetContextThread_t = NTSTATUS(NTAPI*)(HANDLE, PCONTEXT);
	using NtSetContextThread_t = NTSTATUS(NTAPI*)(HANDLE, PCONTEXT);

	const auto ntdll{ ::GetModuleHandleW(L"ntdll.dll") };
	if (!ntdll)
		return false;

	const auto create{ reinterpret_cast<NtCreateThreadEx_t>(::GetProcAddress(ntdll, "NtCreateThreadEx")) };
	const auto get_ctx{ reinterpret_cast<NtGetContextThread_t>(::GetProcAddress(ntdll, "NtGetContextThread")) };
	const auto set_ctx{ reinterpret_cast<NtSetContextThread_t>(::GetProcAddress(ntdll, "NtSetContextThread")) };
	const auto start{ ::GetProcAddress(ntdll, "RtlUserThreadStart") };
	if (!create || !get_ctx || !set_ctx || !start)
		return false;

	HANDLE thread{ nullptr };
	const auto st{ create(&thread, THREAD_ALL_ACCESS, nullptr, ::GetCurrentProcess(), start, nullptr,
		CREATE_SUSPENDED, 0, 0, 0, nullptr) };
	diag::log("spawn: NtCreateThreadEx status=0x%08x handle=%p\n", (unsigned)st, thread);
	if (st < 0 || !thread)
		return false;

	CONTEXT ctx{};
	ctx.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
	if (get_ctx(thread, &ctx) < 0) {
		::CloseHandle(thread);
		return false;
	}

	// Kernel enters new threads at RtlUserThreadStart(RCX=StartAddress, RDX=Parameter).
	// Point its arguments at our worker so the recorded start address is ntdll's.
	ctx.Rip = reinterpret_cast<DWORD64>(start);
	ctx.Rcx = reinterpret_cast<DWORD64>(&DllAttach);
	ctx.Rdx = 0;

	if (set_ctx(thread, &ctx) < 0) {
		diag::log("spawn: set context failed\n");
		::CloseHandle(thread);
		return false;
	}
	diag::log("spawn: context set, rip=%p rcx=%p\n", (void*)ctx.Rip, (void*)ctx.Rcx);
	::ResumeThread(thread);
	diag::log("spawn: resumed\n");
	::CloseHandle(thread);
	return true;
}

__declspec(safebuffers) BOOL APIENTRY DllMain(const HMODULE hModule, const DWORD reason, [[maybe_unused]] LPVOID reserved)
{
	DisableThreadLibraryCalls(hModule);

	if (reason != DLL_PROCESS_ATTACH)
		return FALSE;

	// The loader also LoadLibrary()s this file in its own process purely to
	// read the export address. Only initialize inside the actual game.
	const auto gameName{ OBF("League of Legends.exe") };
	const std::wstring wgameName(gameName.begin(), gameName.end());
	const auto game{ ::GetModuleHandleW(wgameName.c_str()) };
	diag::log("DllMain attach pid=%lu game=%p\n", ::GetCurrentProcessId(), (void*)game);
	if (!game)
		return TRUE;

	::HideThread(::GetCurrentThread());
	std::setlocale(LC_ALL, ".utf8");
	g_self_module = hModule;

	// Pin the module: the loader drops the hook and exits as soon as it is
	// signalled, and the hook removal would otherwise unload us.
	{
		HMODULE pinned{ nullptr };
		::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
			reinterpret_cast<LPCWSTR>(&DllAttach), &pinned);
	}
	// Thread start address spoofing via NtCreateThreadEx/RtlUserThreadStart did
	// not reach DllAttach on this build; use the standard CRT thread.
	::_beginthreadex(nullptr, 0u, reinterpret_cast<_beginthreadex_proc_type>(DllAttach), nullptr, 0u, nullptr);
	::CloseHandle(hModule);
	return TRUE;
}
