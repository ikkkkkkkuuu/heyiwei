#include <algorithm>
#include <Windows.h>
#include <ShlObj.h>

#include "CheatManager.hpp"
#include "obf.hpp"

void Config::init() noexcept
{
	PWSTR documents = nullptr;
	if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &documents))) {
		this->path = std::filesystem::path(documents) / OBF("Cache64") / OBF("d3d_shader.bin");
	}
	CoTaskMemFree(documents);
}

bool Config::save() noexcept
{
	const auto player{ cheatManager.memory->localPlayer };
	const auto saved = saveTo(path, player ? player->get_character_data_stack()->model_str() : "");
	if (!saved)
		cheatManager.logger->addLog("[!!] Could not save configuration. Changes are in memory only.\n");
	return saved;
}

bool Config::load() noexcept
{
	const auto player{ cheatManager.memory->localPlayer };
	if (!loadFrom(path, player ? player->get_character_data_stack()->model_str() : ""))
		return false;

	if (cheatManager.database) {
		if (!cheatManager.database->minions_skins.empty()) {
			const auto maxMinion{ static_cast<std::int32_t>(cheatManager.database->minions_skins.size()) };
			const auto oldMinion{ this->current_combo_minion_index };
			this->current_combo_minion_index = std::clamp(this->current_combo_minion_index, 0, maxMinion);
			if (this->current_combo_minion_index != oldMinion)
				cheatManager.logger->addLog("[!!] Clamped minion combo %d->%d (skin list changed).\n", oldMinion, this->current_combo_minion_index);
			this->current_minion_skin_index = this->current_combo_minion_index - 1;
		}
		if (!cheatManager.database->turret_skins.empty()) {
			const auto maxTurret{ static_cast<std::int32_t>(cheatManager.database->turret_skins.size()) };
			const auto oldOrder{ this->current_combo_order_turret_index };
			const auto oldChaos{ this->current_combo_chaos_turret_index };
			this->current_combo_order_turret_index = std::clamp(this->current_combo_order_turret_index, 0, maxTurret);
			this->current_combo_chaos_turret_index = std::clamp(this->current_combo_chaos_turret_index, 0, maxTurret);
			if (this->current_combo_order_turret_index != oldOrder)
				cheatManager.logger->addLog("[!!] Clamped order-turret %d->%d (skin list changed).\n", oldOrder, this->current_combo_order_turret_index);
			if (this->current_combo_chaos_turret_index != oldChaos)
				cheatManager.logger->addLog("[!!] Clamped chaos-turret %d->%d (skin list changed).\n", oldChaos, this->current_combo_chaos_turret_index);
		}
	}
	if (this->current_combo_minion_index != 0 || this->current_combo_order_turret_index != 0 || this->current_combo_chaos_turret_index != 0)
		cheatManager.logger->addLog("[OK] Loaded Global combos (minion %d, order %d, chaos %d).\n", this->current_combo_minion_index, this->current_combo_order_turret_index, this->current_combo_chaos_turret_index);
	return true;
}
