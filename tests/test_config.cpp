#include "Config.hpp"
#include "GUI.hpp"
#include "imgui/imgui_internal.h"

#include <cassert>
#include <fstream>
#include <iostream>
#include <Windows.h>

#ifdef NDEBUG
#error The regression tests require assertions.
#endif

namespace fs = std::filesystem;

static void put(const fs::path& file, const std::string& text)
{
	std::ofstream out(file, std::ios::binary);
	out << text;
	out.close();
	assert(out);
}

static std::string read(const fs::path& file)
{
	std::ifstream in(file, std::ios::binary);
	assert(in);
	return { std::istreambuf_iterator<char>(in), {} };
}

static void checkValidation(const fs::path& file)
{
	Config settings;
	settings.fontScale = 1.5f;
	assert(!settings.loadFrom(file, ""));
	for (auto text : { "", "{", "null", "[]", "42", "true" }) {
		put(file, text);
		assert(!settings.loadFrom(file, ""));
		assert(settings.fontScale == 1.5f);
		assert(!settings.saveTo(file, ""));
		assert(read(file) == text);
	}

	put(file, R"({
		"fontScale":"1.5", "menuKey":null, "previousSkinKey":"unknown", "nextSkinKey":"NONE",
		"isOpen":"true", "quickSkinChange":1, "heroName":false, "raibowText":true,
		"current_ward_skin_index":-2, "current_combo_minion_index":1.2,
		"current_combo_ward_index":2147483648, "first.current_combo_skin_index":-3,
		"current_combo_ally_skin_index":{"oops":2, "6xx":1, "":1, "-2":5, "8":false,
			"9":-1, "7":2147483648, "18446744073709551616":1, "18446744073709551615":4},
		"current_combo_enemy_skin_index":false, "current_combo_jungle_mob_skin_index":[2]
	})");
	assert(settings.loadFrom(file, "first"));
	assert(settings.fontScale == 1.f && settings.menuKey == KeyBind::INSERT);
	assert(settings.previousSkinKey == KeyBind::PAGE_DOWN && settings.nextSkinKey == KeyBind::NONE);
	assert(settings.isOpen && !settings.quickSkinChange && !settings.heroName && settings.rainbowText);
	assert(settings.current_ward_skin_index == -1 && settings.current_combo_minion_index == 0);
	assert(settings.current_combo_skin_index == 0 && settings.current_combo_ward_index == 0);
	assert(settings.current_combo_ally_skin_index.size() == 1);
	assert(settings.current_combo_ally_skin_index.at(UINT64_MAX) == 4);
	assert(settings.current_combo_enemy_skin_index.empty() && settings.current_combo_jungle_mob_skin_index.empty());
	assert(settings.saveTo(file, "first"));

	put(file, R"({"fontScale":1e200})");
	assert(settings.loadFrom(file, "") && settings.fontScale == 2.f);
	assert(settings.current_combo_ally_skin_index.empty());
	put(file, R"({"fontScale":0})");
	assert(settings.loadFrom(file, "") && settings.fontScale == 1.f);
}

static void checkSaveAndReset(const fs::path& file)
{
	Config settings;
	settings.fontScale = 1.25f;
	settings.rainbowText = true;
	settings.current_combo_skin_index = 3;
	settings.current_combo_ally_skin_index[1] = 2;
	settings.current_combo_enemy_skin_index[2] = 3;
	settings.current_combo_jungle_mob_skin_index[3] = 4;
	assert(settings.saveTo(file, "first"));

	const auto before = read(file);
	Config blocked;
	const auto exclusive = CreateFileW(file.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
	assert(exclusive != INVALID_HANDLE_VALUE);
	assert(!blocked.loadFrom(file, "first"));
	assert(CloseHandle(exclusive));
	assert(!blocked.saveTo(file, "first"));
	assert(read(file) == before);
	assert(blocked.loadFrom(file, "first") && blocked.saveTo(file, "first"));

	settings.fontScale = 2.f;
	const auto lock = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	assert(lock != INVALID_HANDLE_VALUE);
	assert(!settings.saveTo(file, "second"));
	assert(CloseHandle(lock));
	assert(read(file) == before);
	assert(!settings.saveTo(file, "\xff")); // JSON serialization fails before replacement.
	assert(read(file) == before);
	assert(std::distance(fs::directory_iterator(file.parent_path()), fs::directory_iterator{}) == 1);

	settings.current_combo_ally_skin_index.clear();
	settings.current_combo_skin_index = 7;
	assert(settings.saveTo(file, "second"));
	Config reloaded;
	assert(reloaded.loadFrom(file, "first"));
	assert(reloaded.current_combo_skin_index == 3 && reloaded.fontScale == 2.f);
	assert(reloaded.current_combo_ally_skin_index.empty());
	assert(reloaded.current_combo_enemy_skin_index.at(2) == 3);
	assert(reloaded.current_combo_jungle_mob_skin_index.at(3) == 4);
	assert(reloaded.loadFrom(file, "second") && reloaded.current_combo_skin_index == 7);

	reloaded.reset();
	assert(reloaded.saveTo(file, ""));
	assert(settings.loadFrom(file, "first"));
	assert(settings.current_combo_skin_index == 0 && settings.fontScale == 1.f && !settings.rainbowText);
	assert(settings.loadFrom(file, "second") && settings.current_combo_skin_index == 0);
	assert(settings.current_combo_ally_skin_index.empty() && settings.current_combo_enemy_skin_index.empty());
	assert(settings.current_combo_jungle_mob_skin_index.empty());
}

static void checkTabBalance()
{
	const auto context = ImGui::CreateContext();
	auto& io = ImGui::GetIO();
	io.IniFilename = nullptr;
	io.DisplaySize = { 800, 600 };
	io.Fonts->Build();
	int rendered = 0;
	for (int i = 0; i <= 300; ++i) {
		ImGui::NewFrame();
		ImGui::SetNextWindowCollapsed(i == 300);
		ImGui::Begin("Settings");
		const auto window = ImGui::GetCurrentWindow();
		const auto depth = window->IDStack.Size;
		drawSettingsTabs([&] {
			++rendered;
			if (ImGui::BeginTabItem("Extras"))
				ImGui::EndTabItem();
		});
		assert(context->CurrentTabBarStack.empty() && window->IDStack.Size == depth);
		ImGui::End();
		ImGui::Render();
	}
	assert(rendered == 300);
	ImGui::DestroyContext(context);
	std::cout << "Settings tab and ID stacks balanced for 300 frames.\n";
}

int main()
{
	const auto root = fs::temp_directory_path() / (L"config-test-" + std::to_wstring(GetCurrentProcessId()));
	assert(fs::create_directory(root));
	const auto file = root / L"设置.json";
	checkValidation(file);
	assert(fs::remove(file));
	checkSaveAndReset(file);
	assert(fs::remove(file));
	assert(fs::remove(root));
	std::cout << "Config validation, replacement, round trip and reset passed.\n";
	checkTabBalance();
}
