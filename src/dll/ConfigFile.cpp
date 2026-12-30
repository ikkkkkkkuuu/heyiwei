#include "Config.hpp"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <fstream>
#include <optional>
#include <utility>
#include <Windows.h>

namespace {
	using IndexMap = std::map<std::uint64_t, std::int32_t>;

	// Never truncate the last good file. Stage in the same directory so the
	// final rename cannot turn into a cross-volume copy.
	bool writeFile(const std::filesystem::path& file, const std::string& bytes, bool allowReplace)
	{
		if (file.empty() || !std::in_range<DWORD>(bytes.size()))
			return false;

		std::error_code ec;
		if (file.has_parent_path())
			std::filesystem::create_directories(file.parent_path(), ec);
		if (ec)
			return false;

		static std::atomic_uint64_t sequence{ 0 };
		auto temp = file;
		temp += L"." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(sequence++) + L".tmp";
		const auto handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (handle == INVALID_HANDLE_VALUE)
			return false;

		DWORD written{};
		const bool complete = WriteFile(handle, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)
			&& written == bytes.size() && FlushFileBuffers(handle);
		const DWORD flags = MOVEFILE_WRITE_THROUGH | (allowReplace ? MOVEFILE_REPLACE_EXISTING : 0);
		if (CloseHandle(handle) && complete && MoveFileExW(temp.c_str(), file.c_str(), flags))
			return true;

		DeleteFileW(temp.c_str());
		return false;
	}

	std::optional<std::int32_t> indexValue(const json& value, std::int32_t minimum = 0)
	{
		if (value.is_number_unsigned()) {
			const auto n = value.get<std::uint64_t>();
			if (std::in_range<std::int32_t>(n))
				return static_cast<std::int32_t>(n);
		} else if (value.is_number_integer()) {
			const auto n = value.get<std::int64_t>();
			if (n >= minimum && std::in_range<std::int32_t>(n))
				return static_cast<std::int32_t>(n);
		}
		return std::nullopt;
	}

	void readMap(const json& value, IndexMap& result)
	{
		if (!value.is_object())
			return;
		for (const auto& entry : value.items()) {
			const auto& key = entry.key();
			const auto end = key.data() + key.size();
			std::uint64_t id{};
			const auto parsed = std::from_chars(key.data(), end, id);
			if (parsed.ec == std::errc{} && parsed.ptr == end) {
				if (const auto index = indexValue(entry.value()))
					result[id] = *index;
			}
		}
	}

	json writeMap(const IndexMap& values)
	{
		auto result = json::object();
		for (const auto& [id, index] : values)
			result[std::to_string(id)] = index;
		return result;
	}

	KeyBind readKey(const json& value, KeyBind fallback)
	{
		if (!value.is_string())
			return fallback;
		const auto& name = value.get_ref<const std::string&>();
		const KeyBind key(name.c_str());
		return name == key.toString() ? key : fallback;
	}
}

bool Config::loadFrom(const std::filesystem::path& file, const std::string& model) noexcept
try {
	// A failed read must not authorize a later save over an unreadable file.
	lastGoodFile.clear();
	std::ifstream in(file, std::ios::binary);
	if (!in)
		return false;
	auto data = json::parse(in, nullptr, false, true);
	if (in.bad() || !data.is_object())
		return false;

	// Start from the constructor defaults, even when reloading a shorter file.
	Config next;
	next.path = path;
	next.lastGoodFile = file;
	const json missing;
	const auto field = [&](const std::string& name) -> const json& {
		const auto it = data.find(name);
		return it == data.end() ? missing : *it;
	};
	const auto readBool = [&](const char* name, bool& value) {
		const auto& item = field(name);
		if (item.is_boolean())
			value = item.get<bool>();
	};

	next.menuKey = readKey(field("menuKey"), next.menuKey);
	next.nextSkinKey = readKey(field("nextSkinKey"), next.nextSkinKey);
	next.previousSkinKey = readKey(field("previousSkinKey"), next.previousSkinKey);
	readBool("heroName", next.heroName);
	readBool("raibowText", next.rainbowText); // Retain the original on-disk spelling.
	readBool("quickSkinChange", next.quickSkinChange);
	readBool("isOpen", next.isOpen);
	if (const auto& scale = field("fontScale"); scale.is_number())
		next.fontScale = static_cast<float>(std::clamp(scale.get<double>(), 1.0, 2.0));

	if (!model.empty())
		next.current_combo_skin_index = indexValue(field(model + ".current_combo_skin_index")).value_or(0);
	next.current_combo_ward_index = indexValue(field("current_combo_ward_index")).value_or(0);
	next.current_ward_skin_index = indexValue(field("current_ward_skin_index"), -1).value_or(-1);
	next.current_minion_skin_index = indexValue(field("current_minion_skin_index"), -1).value_or(-1);
	next.current_combo_minion_index = indexValue(field("current_combo_minion_index")).value_or(0);
	next.current_combo_order_turret_index = indexValue(field("current_combo_order_turret_index")).value_or(0);
	next.current_combo_chaos_turret_index = indexValue(field("current_combo_chaos_turret_index")).value_or(0);
	readMap(field("current_combo_ally_skin_index"), next.current_combo_ally_skin_index);
	readMap(field("current_combo_enemy_skin_index"), next.current_combo_enemy_skin_index);
	readMap(field("current_combo_jungle_mob_skin_index"), next.current_combo_jungle_mob_skin_index);
	next.config_json = std::move(data);
	*this = std::move(next);
	return true;
} catch (const std::exception&) {
	return false;
}

bool Config::saveTo(const std::filesystem::path& file, const std::string& model) noexcept
try {
	// Preserve other profiles, but replace each map in full so deleted keys stay deleted.
	auto data = config_json;
	if (!model.empty())
		data[model + ".current_combo_skin_index"] = current_combo_skin_index;
	data["menuKey"] = menuKey.toString();
	data["nextSkinKey"] = nextSkinKey.toString();
	data["previousSkinKey"] = previousSkinKey.toString();
	data["heroName"] = heroName;
	data["raibowText"] = rainbowText;
	data["quickSkinChange"] = quickSkinChange;
	data["isOpen"] = isOpen;
	data["fontScale"] = fontScale;
	data["current_combo_ward_index"] = current_combo_ward_index;
	data["current_ward_skin_index"] = current_ward_skin_index;
	data["current_minion_skin_index"] = current_minion_skin_index;
	data["current_combo_minion_index"] = current_combo_minion_index;
	data["current_combo_order_turret_index"] = current_combo_order_turret_index;
	data["current_combo_chaos_turret_index"] = current_combo_chaos_turret_index;
	data["current_combo_ally_skin_index"] = writeMap(current_combo_ally_skin_index);
	data["current_combo_enemy_skin_index"] = writeMap(current_combo_enemy_skin_index);
	data["current_combo_jungle_mob_skin_index"] = writeMap(current_combo_jungle_mob_skin_index);

	auto target = file;
	if (!writeFile(target, data.dump(), target == lastGoodFile))
		return false;
	lastGoodFile = std::move(target);
	config_json = std::move(data);
	return true;
} catch (const std::exception&) {
	return false;
}

void Config::reset() noexcept
{
	Config defaults;
	defaults.path = std::move(path);
	defaults.lastGoodFile = std::move(lastGoodFile);
	*this = std::move(defaults);
}
