#pragma warning(disable: 28182 6011)

#include <Windows.h>
#include <chrono>
#include <cstring>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include "CheatManager.hpp"
#include "Memory.hpp"
#include "Offsets.hpp"
#include "diag.hpp"

[[nodiscard]] static std::uint8_t* scan_pattern(std::uint8_t* scanBytes, std::size_t sizeOfImage,
	const std::int32_t* d, std::size_t s, const unsigned max_mismatch) noexcept
{
	MEMORY_BASIC_INFORMATION mbi{ nullptr };
	const std::uint8_t* next_check_address{ nullptr };

	for (auto i{ 0ul }; i < sizeOfImage - s; ++i) {
		unsigned mismatches{ 0 };
		bool found{ true };
		for (auto j{ 0ul }; j < s; ++j) {
			const auto current_address{ scanBytes + i + j };
			if (current_address >= next_check_address) {
				if (!::VirtualQuery(current_address, &mbi, sizeof(mbi))) {
					found = false;
					break;
				}

				if (mbi.Protect == PAGE_NOACCESS) {
					i += reinterpret_cast<std::uintptr_t>(mbi.BaseAddress) + mbi.RegionSize - (reinterpret_cast<std::uintptr_t>(scanBytes) + i);
					i--;
					found = false;
					break;
				}
				next_check_address = static_cast<std::uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
			}

			if (d[j] != -1 && scanBytes[i + j] != d[j]) {
				if (++mismatches > max_mismatch) {
					found = false;
					break;
				}
			}
		}

		if (found)
			return &scanBytes[i];
	}
	return nullptr;
}

[[nodiscard]] static std::uint8_t* find_signature(const wchar_t* szModule, const char* szSignature) noexcept
{
	const auto module{ ::GetModuleHandleW(szModule) };

	using bytes_t = std::vector<std::int32_t>;

	static const auto pattern_to_byte = [](const char* pattern) noexcept -> bytes_t
	{
		bytes_t bytes{};
		const auto start{ const_cast<char*>(pattern) };
		const auto end{ const_cast<char*>(pattern) + strlen(pattern) };

		for (auto current{ start }; current < end; ++current) {
			if (*current == '?') {
				++current;
				if (*current == '?')
					++current;
				bytes.push_back(-1);
			} else {
				bytes.push_back(strtoul(current, &current, 16));
			}
		}

		return bytes;
	};

	const auto dosHeader{ reinterpret_cast<PIMAGE_DOS_HEADER>(module) };
	const auto ntHeaders{ reinterpret_cast<PIMAGE_NT_HEADERS>(reinterpret_cast<std::uint8_t*>(module) + dosHeader->e_lfanew) };
	// ACE 改造过的 .ace 节在内存中的 VirtualSize 远大于磁盘 SizeOfRawData，
	// 只扫第一个节区的 raw 大小会漏掉大部分代码。扫整个映像，不可读区域由
	// 下面的 VirtualQuery 跳过。
	const auto sizeOfImage{ ntHeaders->OptionalHeader.SizeOfImage };
	const auto patternBytes{ pattern_to_byte(szSignature) };
	const auto scanBytes{ reinterpret_cast<std::uint8_t*>(module) };

	const auto s{ patternBytes.size() };
	const auto d{ patternBytes.data() };

	if (auto exact{ scan_pattern(scanBytes, sizeOfImage, d, s, 0) })
		return exact;
	// Quick-fix fallback: tolerate up to 2 changed bytes (small patch shifts).
	return scan_pattern(scanBytes, sizeOfImage, d, s, 2);
}

void Memory::update(bool gameClient) noexcept
{
	if (gameClient) {
		this->client = *reinterpret_cast<GameClient**>(this->base + offsets::global::GameClient);
	} else {
		this->localPlayer = *reinterpret_cast<AIBaseCommon**>(this->base + offsets::global::Player);
		this->heroList = *reinterpret_cast<ManagerTemplate<AIHero>**>(this->base + offsets::global::ManagerTemplate_AIHero_);
		this->minionList = *reinterpret_cast<ManagerTemplate<AIMinionClient>**>(this->base + offsets::global::ManagerTemplate_AIMinionClient_);
		this->turretList = *reinterpret_cast<ManagerTemplate<AITurret>**>(this->base + offsets::global::ManagerTemplate_AITurret_);
		this->championManager = *reinterpret_cast<ChampionManager**>(this->base + offsets::global::ChampionManager);
		if (offsets::functions::Riot__Renderer__MaterialRegistry__GetSingletonPtr != 0) {
			this->materialRegistry = reinterpret_cast<std::uintptr_t(__fastcall*)()>(this->base + offsets::functions::Riot__Renderer__MaterialRegistry__GetSingletonPtr)();
			this->swapChain = *reinterpret_cast<IDXGISwapChain**>(this->materialRegistry + offsets::MaterialRegistry::SwapChain);
		}
		this->window = *reinterpret_cast<HWND*>(this->base + offsets::global::Riot__g_window);
		this->translateString = reinterpret_cast<translateString_t>(this->base + offsets::functions::translateString_UNSAFE_DONOTUSE);
	}
}

void Memory::Search(bool gameClient)
{
	using namespace std::chrono_literals;

	try {
		this->base = reinterpret_cast<std::uintptr_t>(::GetModuleHandle(nullptr));
		const auto& signatureToSearch{ (gameClient ? this->gameClientSig : this->sigs) };

		for (const auto& sig : signatureToSearch)
			*sig.offset = 0;

		while (true) {
			bool missing_required{ false };
			for (auto& sig : signatureToSearch) {

				if (*sig.offset != 0)
					continue;

				bool resolved{ false };
				for (auto& pattern : sig.pattern) {
					auto address{ find_signature(nullptr, pattern.c_str()) };

					if (!address)
						continue;

					address += sig.additional; // Matched instruction starts inside the shared signature.
					if (sig.offset == &offsets::global::GameClient) {
						if (address[10] != 0x81 || address[11] != 0xF1)
							continue;
						if (address[16] == 0xC1) {
							// 16.24 layout: xor -> ror -> xor -> sub
							if (address[17] != 0xC9 || address[18] >= 32 || address[19] != 0x81
								|| address[20] != 0xF1 || address[25] != 0x81 || address[26] != 0xE9)
								continue;
							std::memcpy(&offsets::encoding::GameClientXor, address + 12, sizeof(std::uint32_t));
							offsets::encoding::GameClientRotate = address[18];
							std::memcpy(&offsets::encoding::GameClientXor2, address + 21, sizeof(std::uint32_t));
							std::memcpy(&offsets::encoding::GameClientAdd, address + 27, sizeof(std::uint32_t));
							offsets::encoding::GameClientRotate2 = 0;
							offsets::encoding::GameClientMode2 = true;
						} else {
							if (address[24] >= 32 || address[33] >= 32)
								continue;
							offsets::encoding::GameClientRotate = address[24];
							std::memcpy(&offsets::encoding::GameClientXor, address + 12, sizeof(std::uint32_t));
							std::memcpy(&offsets::encoding::GameClientAdd, address + 18, sizeof(std::uint32_t));
							std::memcpy(&offsets::encoding::GameClientXor2, address + 27, sizeof(std::uint32_t));
							offsets::encoding::GameClientRotate2 = address[33];
							offsets::encoding::GameClientMode2 = false;
						}
					} else if (sig.offset == &offsets::AIBaseCommon::SkinId) {
						std::uint32_t field_offset{};
						std::memcpy(&field_offset, address + 22, sizeof(field_offset));
						if (!field_offset || address[-21] != 0x81 || address[-20] != 0xF6 || address[-5] >= 32)
							continue;
						offsets::encoding::SkinIdRotate1 = address[-5];
						std::memcpy(&offsets::encoding::SkinIdXor, address - 19, sizeof(std::uint32_t));
						std::memcpy(&offsets::encoding::SkinIdAdd, address + 16, sizeof(std::uint32_t));
						*sig.offset = field_offset;
						resolved = true;
						break;
					}

					if (sig.read)
						address = *reinterpret_cast<std::uint8_t**>(address + (pattern.find_first_of('?') / 3));
					else if (sig.relative)
						address = address + *reinterpret_cast<std::uint32_t*>(address + 3) + 7;
					else if (address[0] == 0xE8)
						address = address + *reinterpret_cast<std::uint32_t*>(address + 1) + 5;

					if (sig.sub_base)
						address -= this->base;

					*sig.offset = reinterpret_cast<std::uint32_t>(address);
					resolved = true;
					break;
				}

				if (!resolved && !sig.optional)
					missing_required = true;
			}

			if (!missing_required) {
				for (const auto& sig : signatureToSearch) {
					if (*sig.offset == 0 && !sig.pattern.empty())
						diag::log("optional unresolved: %s\n", sig.pattern[0].c_str());
				}
				break;
			}

			{
				int found{ 0 };
				const char* first_missing{ "" };
				for (const auto& sig : signatureToSearch) {
					if (*sig.offset)
						++found;
					else if (!*first_missing && !sig.optional && !sig.pattern.empty())
						first_missing = sig.pattern[0].c_str();
				}
				diag::log("pass(gc=%d): %d/%d found, first_missing=%s\n", (int)gameClient, found,
					(int)signatureToSearch.size(), first_missing);
			}

			std::this_thread::sleep_for(2s);
		}
		this->update(gameClient);
	} catch (const std::exception&) {
		cheatManager.logger->addLog("scan aborted, retrying...\n");
	}
}
