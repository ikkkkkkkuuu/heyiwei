#pragma once

#include <mutex>

#include "imgui/imgui.h"

inline void drawSettingsTabs(const auto& drawItems)
{
	if (ImGui::BeginTabBar("TabBar", ImGuiTabBarFlags_Reorderable | ImGuiTabBarFlags_FittingPolicyScroll | ImGuiTabBarFlags_NoTooltip)) {
		drawItems();
		ImGui::EndTabBar();
	}
}

class GUI {
public:
	void render() noexcept;

	bool is_open{ true };
	std::once_flag set_font_scale;
private:
	char str_buffer[256];
};
