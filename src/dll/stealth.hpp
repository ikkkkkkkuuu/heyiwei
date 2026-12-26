#pragma once

#include <Windows.h>
#include <winternl.h>
#include <intrin.h>

#include <cstdint>

namespace stealth {

	// Matches the native LDR_DATA_TABLE_ENTRY prefix on x64.
	struct LdrDataTableEntry {
		LIST_ENTRY InLoadOrderLinks;
		LIST_ENTRY InMemoryOrderLinks;
		LIST_ENTRY InInitializationOrderLinks;
		PVOID DllBase;
		PVOID EntryPoint;
		ULONG SizeOfImage;
		UNICODE_STRING FullDllName;
		UNICODE_STRING BaseDllName;
	};

	struct PebLdrData {
		ULONG Length;
		BOOLEAN Initialized;
		PVOID SsHandle;
		LIST_ENTRY InLoadOrderModuleList;
		LIST_ENTRY InMemoryOrderModuleList;
		LIST_ENTRY InInitializationOrderModuleList;
	};

	// Removes our module from the three PEB loader lists so that
	// EnumProcessModules / Process32 module walks stop seeing it.
	// .pdata is untouched, so x64 SEH unwind still works inside this module.
	inline bool unlink_module(HMODULE module) noexcept
	{
		if (!module)
			return false;

		__try {
			const auto peb{ reinterpret_cast<std::uint8_t*>(__readgsqword(0x60)) };
			if (!peb)
				return false;

			const auto ldr{ *reinterpret_cast<PebLdrData**>(peb + 0x18) };
			if (!ldr)
				return false;

			const auto head{ &ldr->InMemoryOrderModuleList };
			for (auto current{ head->Flink }; current && current != head; current = current->Flink) {
				const auto entry{ CONTAINING_RECORD(current, LdrDataTableEntry, InMemoryOrderLinks) };
				if (entry->DllBase != module)
					continue;

				LIST_ENTRY* lists[]{ &entry->InLoadOrderLinks, &entry->InMemoryOrderLinks, &entry->InInitializationOrderLinks };
				for (auto list : lists) {
					if (list->Flink && list->Blink) {
						list->Blink->Flink = list->Flink;
						list->Flink->Blink = list->Blink;
					}
				}
				return true;
			}
		} __except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
		return false;
	}

}
