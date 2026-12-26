#include <Windows.h>
#include <cctype>
#include <cstdint>
#include <cstdio>

#include "../CheatManager.hpp"
#include "../Offsets.hpp"
#include "../diag.hpp"

#include "CharacterDataStack.hpp"

std::uint64_t CharacterDataStack::base_skin_offset() noexcept
{
	return offsets::AIBaseCommon::CharacterDataStackBaseSkin;
}

bool CharacterDataStack::layout_verified() noexcept
{
	return offsets::AIBaseCommon::CharacterDataStackBaseSkin == 0x18;
}

const char* CharacterDataStack::model_str() noexcept
{
	const auto off{ offsets::AIBaseCommon::CharacterDataStackBaseSkin };
	if (off == 0)
		return "";
	const auto str{ *reinterpret_cast<const char* const*>(reinterpret_cast<std::uintptr_t>(this) + off) };
	return str ? str : "";
}

std::int32_t& CharacterDataStack::skin_ref() noexcept
{
	static std::int32_t dummy{ 0 };
	const auto off{ offsets::AIBaseCommon::CharacterDataStackSkin };
	if (off == 0)
		return dummy;
	return *reinterpret_cast<std::int32_t*>(reinterpret_cast<std::uintptr_t>(this) + off);
}

std::int8_t& CharacterDataStack::gear_ref() noexcept
{
	static std::int8_t dummy{ -1 };
	const auto off{ offsets::AIBaseCommon::CharacterDataStackBaseSkin };
	// Gear position is only known for the international layout.
	if (off != 0x18)
		return dummy;
	return *reinterpret_cast<std::int8_t*>(reinterpret_cast<std::uintptr_t>(this) + off + 0x84);
}

namespace {
	bool readable(const void* p) noexcept
	{
		MEMORY_BASIC_INFORMATION mbi{};
		if (!::VirtualQuery(p, &mbi, sizeof(mbi)))
			return false;
		if (mbi.State != MEM_COMMIT)
			return false;
		return (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0;
	}
}

void CharacterDataStack::probe_layout(const void* player) noexcept
{
	const auto data_off{ offsets::AIBaseCommon::CharacterDataStack };
	if (!player || data_off == 0)
		return;

	const auto block{ reinterpret_cast<const std::uint8_t*>(reinterpret_cast<std::uintptr_t>(player) + data_off) };
	if (!readable(block))
		return;

	for (std::uint64_t off = 0; off < 0x2E00; off += 8) {
		const auto astr{ block + off };
		if (!readable(astr))
			continue;

		const auto str{ *reinterpret_cast<const char* const*>(astr) };
		const auto len{ *reinterpret_cast<const std::int32_t*>(astr + 8) };
		const auto cap{ *reinterpret_cast<const std::int32_t*>(astr + 12) };

		if (!str || len <= 0 || len > 0x40 || cap < len || cap > 0x1000)
			continue;
		if (!readable(str) || !readable(str + 16))
			continue;

		char hexbuf[64]{};
		for (int i = 0; i < 16; ++i)
			std::snprintf(hexbuf + i * 3, 4, "%02x ", static_cast<unsigned char>(str[i]));

		diag::log("cand off=0x%llx len=%d cap=%d hex=%s\n",
			(unsigned long long)off, len, cap, hexbuf);

		bool alnum{ true };
		for (int i = 0; i < len; ++i) {
			const auto c{ static_cast<unsigned char>(str[i]) };
			if (!(std::isalnum(c) || c == '_' || c == '.')) {
				alnum = false;
				break;
			}
		}
		if (!alnum)
			continue;

		// Layout (verified against the dump / Update disassembly): skin is at
		// base_skin + 0x20, gear at base_skin + 0x84.
		offsets::AIBaseCommon::CharacterDataStackBaseSkin = off;
		offsets::AIBaseCommon::CharacterDataStackSkin = off + 0x20;
		const auto skin_value{ *reinterpret_cast<const std::int32_t*>(astr + 0x20) };
		const auto gear_value{ *reinterpret_cast<const std::int8_t*>(astr + 0x84) };
		diag::log("probed base_skin off=0x%llx skin off=0x%llx skin=%d gear=%d\n",
			(unsigned long long)off, (unsigned long long)(off + 0x20), skin_value, (int)gear_value);
		return;
	}

	// Diagnostic: resolve every pointer in the player object; log the ones that
	// point at printable text (to locate the champion model name).
	const auto player_bytes{ reinterpret_cast<const std::uint8_t*>(player) };
	for (std::uint64_t off = 0; off + 8 <= 0x3000; off += 8) {
		const auto p{ *reinterpret_cast<const void* const*>(player_bytes + off) };
		if (!p || !readable(p) || !readable(static_cast<const std::uint8_t*>(p) + 15))
			continue;

		char buf[17]{};
		::memcpy(buf, p, 16);
		bool printable{ true };
		for (int i = 0; i < 16; ++i) {
			if (buf[i] == '\0')
				break;
			if (buf[i] < 32 || buf[i] > 126) {
				printable = false;
				break;
			}
		}
		if (printable && buf[0] != '\0')
			diag::log("ptr off=0x%llx -> %.16s\n", (unsigned long long)off, buf);
	}

	// Diagnostic: look for a pointer to a CharacterDataStack (vector of 0xA0
	// sized entries at +0, base_skin at +0x18 per the Update disassembly).
	for (std::uint64_t off = 0; off + 8 <= 0x3000; off += 8) {
		const auto q{ *reinterpret_cast<const std::uint64_t*>(player_bytes + off) };
		if (q < 0x10000 || !readable(reinterpret_cast<const void*>(q)))
			continue;

		const auto begin{ *reinterpret_cast<const std::uint64_t*>(q) };
		const auto end{ *reinterpret_cast<const std::uint64_t*>(q + 8) };
		if (end < begin || (end - begin) % 0xA0 != 0 || (end - begin) > 0x1000)
			continue;

		const auto astr{ reinterpret_cast<const std::uint8_t*>(q + 0x18) };
		const auto str{ *reinterpret_cast<const char* const*>(astr) };
		const auto len{ *reinterpret_cast<const std::int32_t*>(astr + 8) };
		const auto cap{ *reinterpret_cast<const std::int32_t*>(astr + 12) };
		if (!str || len <= 0 || len > 0x40 || cap < len || cap > 0x1000)
			continue;
		if (!readable(str) || !readable(str + len))
			continue;

		char preview[65]{};
		const auto n{ len < 64 ? len : 64 };
		for (int i = 0; i < n; ++i)
			preview[i] = str[i];
		const auto skin{ *reinterpret_cast<const std::int32_t*>(reinterpret_cast<const std::uint8_t*>(q) + 0x38) };
		diag::log("cds-cand off=0x%llx ptr=%p model=%s skin=%d\n",
			(unsigned long long)off, reinterpret_cast<void*>(q), preview, skin);
	}

	diag::log("probe base_skin: not found\n");
}

void CharacterDataStack::push(const char* model, const std::int32_t skin) const noexcept
{
	using push_t = __int64(__fastcall*)(std::uintptr_t, const char*, std::int32_t, std::int32_t, bool, bool, bool, bool, bool, bool, std::int8_t, const char*, std::int32_t, const char*, std::int32_t, bool, std::int32_t, const char*);
	static const auto _push{ reinterpret_cast<push_t>(cheatManager.memory->base + offsets::functions::CharacterDataStack__Push) };
	_push(std::uintptr_t(this), model, skin, 0, false, false, false, false, true, false, -1, "\x00", 0, "\x00", 0, false, 1, "");
}

void CharacterDataStack::update(const bool change) const noexcept
{
	static const auto _update{ reinterpret_cast<__int64(__fastcall*)(std::uintptr_t, bool)>(cheatManager.memory->base + offsets::functions::CharacterDataStack__Update) };
	_update(std::uintptr_t(this), change);
}
