#include <Windows.h>
#include <TlHelp32.h>
#include <shellapi.h>

#include <cstdio>
#include <string>

static const wchar_t* kGameName = L"League of Legends.exe";
static const wchar_t* kDllName = L"SkinHelper.dll";
static const char* kHookExport = "SkinWinHook";

static HHOOK g_hook{ nullptr };
static HMODULE g_mod{ nullptr };

static void release_hook() noexcept
{
	if (g_hook) {
		::UnhookWindowsHookEx(g_hook);
		g_hook = nullptr;
	}
	if (g_mod) {
		::FreeLibrary(g_mod);
		g_mod = nullptr;
	}
}

struct WindowCtx {
	DWORD pid{ 0 };
	HWND hwnd{ nullptr };
	DWORD tid{ 0 };
	HWND fallback{ nullptr };
	DWORD fallback_tid{ 0 };
};

static BOOL CALLBACK enum_windows_cb(HWND hwnd, LPARAM lparam) noexcept
{
	auto* ctx = reinterpret_cast<WindowCtx*>(lparam);
	DWORD pid{ 0 };
	const auto tid{ ::GetWindowThreadProcessId(hwnd, &pid) };
	if (pid != ctx->pid)
		return TRUE;

	wchar_t cls[128]{};
	::GetClassNameW(hwnd, cls, 128);

	if (::wcscmp(cls, L"RiotWindowClass") == 0) {
		ctx->hwnd = hwnd;
		ctx->tid = tid;
		return FALSE;
	}

	if (!ctx->fallback && ::IsWindowVisible(hwnd)) {
		ctx->fallback = hwnd;
		ctx->fallback_tid = tid;
	}
	return TRUE;
}

static std::wstring exe_directory()
{
	wchar_t buf[MAX_PATH]{};
	const auto len{ ::GetModuleFileNameW(nullptr, buf, MAX_PATH) };
	std::wstring path(buf, len);
	const auto pos{ path.find_last_of(L'\\') };
	return pos == std::wstring::npos ? std::wstring{} : path.substr(0, pos + 1);
}

static DWORD find_game_pid() noexcept
{
	const auto snap{ ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) };
	if (snap == INVALID_HANDLE_VALUE)
		return 0;

	DWORD pid{ 0 };
	PROCESSENTRY32W pe{ sizeof(pe) };
	if (::Process32FirstW(snap, &pe)) {
		do {
			if (::_wcsicmp(pe.szExeFile, kGameName) == 0) {
				pid = pe.th32ProcessID;
				break;
			}
		} while (::Process32NextW(snap, &pe));
	}
	::CloseHandle(snap);
	return pid;
}

static bool is_admin() noexcept
{
	BOOL is_member{ FALSE };
	SID_IDENTIFIER_AUTHORITY nt{ SECURITY_NT_AUTHORITY };
	PSID admin_group{ nullptr };
	if (::AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
			0, 0, 0, 0, 0, 0, &admin_group)) {
		::CheckTokenMembership(nullptr, admin_group, &is_member);
		::FreeSid(admin_group);
	}
	return is_member != FALSE;
}

static void relaunch_as_admin()
{
	wchar_t exe[MAX_PATH]{};
	::GetModuleFileNameW(nullptr, exe, MAX_PATH);
	SHELLEXECUTEINFOW sei{ sizeof(sei) };
	sei.lpVerb = L"runas";
	sei.lpFile = exe;
	sei.nShow = SW_SHOWNORMAL;
	::ShellExecuteExW(&sei);
}

static bool inject_into(DWORD pid, const std::wstring& dll_path)
{
	WindowCtx ctx{ pid };
	::EnumWindows(enum_windows_cb, reinterpret_cast<LPARAM>(&ctx));

	const auto hwnd{ ctx.hwnd ? ctx.hwnd : ctx.fallback };
	const auto tid{ ctx.hwnd ? ctx.tid : ctx.fallback_tid };
	if (!hwnd || !tid)
		return false;

	const auto mod{ ::LoadLibraryW(dll_path.c_str()) };
	if (!mod)
		return false;

	const auto proc{ reinterpret_cast<HOOKPROC>(::GetProcAddress(mod, kHookExport)) };
	if (!proc) {
		::FreeLibrary(mod);
		return false;
	}

	const auto hook{ ::SetWindowsHookExW(WH_GETMESSAGE, proc, mod, tid) };
	if (!hook) {
		::FreeLibrary(mod);
		return false;
	}

	// Wake the target's message pump so it pulls the pending WM_NULL and
	// triggers the WH_GETMESSAGE hook, which loads the DLL there.
	g_hook = hook;
	g_mod = mod;

	for (int i = 0; i < 10; ++i) {
		::PostMessageW(hwnd, WM_NULL, 0, 0);
		::Sleep(100);
	}

	std::wprintf(L"[+] hook installed (pid=%lu, tid=%lu)\n", pid, tid);
	return true;
}

int wmain(int argc, wchar_t** argv)
{
	::SetConsoleOutputCP(CP_UTF8);

	bool show_console{ false };
	for (int i = 1; i < argc; ++i) {
		if (::wcscmp(argv[i], L"--show") == 0)
			show_console = true;
	}
	if (!show_console) {
		if (const auto console{ ::GetConsoleWindow() })
			::ShowWindow(console, SW_HIDE);
	}

	if (!is_admin()) {
		std::wprintf(L"[*] requesting administrator...\n");
		relaunch_as_admin();
		return 0;
	}

	const auto single{ ::CreateMutexW(nullptr, TRUE, L"Local\\D3DShaderCacheMutex") };
	if (single && ::GetLastError() == ERROR_ALREADY_EXISTS) {
		std::wprintf(L"[-] already running\n");
		return 0;
	}

	const auto dll_path{ exe_directory() + kDllName };

	std::wprintf(L"[*] waiting for %s ...\n", kGameName);
	bool injected{ false };
	DWORD hooked_pid{ 0 };

	for (;;) {
		const auto pid{ find_game_pid() };

		if (!pid) {
			if (injected) {
				injected = false;
				hooked_pid = 0;
				release_hook();
				std::wprintf(L"[*] game exited, waiting for next launch...\n");
			}
			::Sleep(1000);
			continue;
		}

		if (injected && pid != hooked_pid) {
			// 新进程（重连 / 重开）：旧钩子作废，重新注入
			injected = false;
			hooked_pid = 0;
			release_hook();
		}

		if (!injected) {
			if (inject_into(pid, dll_path)) {
				injected = true;
				hooked_pid = pid;
			} else {
				::Sleep(1000);
			}
		} else {
			::Sleep(1000);
		}
	}

	return 0;
}
