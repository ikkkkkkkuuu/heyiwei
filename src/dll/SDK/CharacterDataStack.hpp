#pragma once

#include <cstdint>
#include <vector>

#include "CharacterStackData.hpp"

class CharacterDataStack {
public:
	std::vector<CharacterStackData> stack;
	CharacterStackData base_skin;

	// Runtime-probed layout. CN builds have base_skin at a different offset
	// (0x88 measured on 16.23 CN) than the international SDK layout (0x18).
	[[nodiscard]] static std::uint64_t base_skin_offset() noexcept;
	[[nodiscard]] static bool layout_verified() noexcept;
	static void probe_layout(const void* player) noexcept;

	[[nodiscard]] const char* model_str() noexcept;
	[[nodiscard]] std::int32_t& skin_ref() noexcept;
	[[nodiscard]] std::int8_t& gear_ref() noexcept;

	void update(const bool change) const noexcept;
	void push(const char* model, const std::int32_t skin) const noexcept;
};
