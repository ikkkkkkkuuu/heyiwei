#include <cstdint>
#include <intrin.h>
#include <string>

#include "AIBaseCommon.hpp"

#include "../fnv_hash.hpp"
#include "../offsets.hpp"

#include "../CheatManager.hpp"

bool AIBaseCommon::checkSpecialSkins(const char* model, const std::int32_t skin) noexcept
{
	const auto stack{ this->get_character_data_stack() };
	const auto champ_name{ fnv::hash_runtime(stack->model_str()) };

	if (champ_name == FNV("Katarina") && (skin >= 29 && skin <= 36)) {
		stack->gear_ref() = static_cast<std::int8_t>(0);
	} else if (champ_name == FNV("Renekton") && (skin >= 26 && skin <= 32)) {
		stack->gear_ref() = static_cast<std::int8_t>(0);
	} else if (champ_name == FNV("MissFortune") && (skin == 16 || (skin >= 69 && skin <= 75))) {
		stack->gear_ref() = static_cast<std::int8_t>(0);
	} else if (champ_name == FNV("Lux") || champ_name == FNV("Sona")) {
		if ((skin == 7 && champ_name == FNV("Lux")) || (skin == 6 && champ_name == FNV("Sona"))) {
			if (CharacterDataStack::layout_verified()) {
				stack->stack.clear();
				stack->push(model, skin);
				return true;
			}
		} else if (CharacterDataStack::layout_verified()) {
			stack->stack.clear();
		}
	} else if (stack->gear_ref() != static_cast<std::int8_t>(-1) && champ_name != FNV("Kayn")) {
		stack->gear_ref() = static_cast<std::int8_t>(-1);
	}
	
	return false;
}

void AIBaseCommon::change_skin(const char* model, const std::int32_t skin) noexcept
{
	const auto stack{ this->get_character_data_stack() };
	if (!stack)
		return;

	// SkinId signature is optional (16.24 layout not resolved yet). If missing,
	// only set base_skin.skin below and let update() apply it.
	if (offsets::AIBaseCommon::SkinId != 0) {
		// 16.24 CN: ror((skin + Add) ^ Xor, Rot)
		const auto enc{ _rotr((static_cast<std::uint32_t>(skin) + offsets::encoding::SkinIdAdd) ^
			offsets::encoding::SkinIdXor, offsets::encoding::SkinIdRotate1) };
		*reinterpret_cast<std::uint32_t*>(std::uintptr_t(this) + offsets::AIBaseCommon::SkinId) = enc;
	}
	stack->skin_ref() = skin;

	if (!this->checkSpecialSkins(model, skin))
		stack->update(true);
}

