#include "PackRules.h"

#include <algorithm>
#include <cmath>

#include "IniFile.h"

namespace fta
{
	namespace
	{
		// "name >= 3": split at the first comparison sign.
		bool ParseGlobal(const std::string& a_text, PackCondition& a_out)
		{
			const auto at = a_text.find_first_of("=!<>");
			if (at == std::string::npos) return false;
			const std::size_t length = at + 1 < a_text.size() && a_text[at + 1] == '=' ? 2 : 1;
			const auto        sign = a_text.substr(at, length);
			if (sign == "==" || sign == "=") a_out.op = 0;
			else if (sign == "!=") a_out.op = 1;
			else if (sign == "<") a_out.op = 2;
			else if (sign == "<=") a_out.op = 3;
			else if (sign == ">") a_out.op = 4;
			else if (sign == ">=") a_out.op = 5;
			else return false;
			a_out.name = IniTrim(std::string_view(a_text).substr(0, at));
			const auto value = IniTrim(std::string_view(a_text).substr(at + length));
			char*      end = nullptr;
			a_out.value = std::strtof(value.c_str(), &end);
			return !a_out.name.empty() && !value.empty() && end == value.c_str() + value.size();
		}

		// "Plugin.esp|0x123 * 2"
		PackActor ParseActor(const std::string& a_text)
		{
			PackActor out;
			const auto star = a_text.rfind('*');
			if (star == std::string::npos) {
				out.spec = a_text;
				return out;
			}
			out.spec = IniTrim(std::string_view(a_text).substr(0, star));
			out.count = std::clamp(std::atoi(a_text.c_str() + star + 1), 1, 12);
			return out;
		}
	}

	std::vector<PackEncounter> ParsePack(std::string_view a_text, const std::string& a_file, std::vector<std::string>& a_problems)
	{
		std::vector<PackEncounter> out;
		for (const auto& section : ParseIni(a_text)) {
			if (!IniLower(section.name).starts_with("encounter.")) continue;
			PackEncounter pack;
			pack.id = IniTrim(std::string_view(section.name).substr(10));
			pack.file = a_file;
			auto bad = [&](const std::string& a_why) { a_problems.push_back(a_file + ": [" + section.name + "] " + a_why); };
			if (pack.id.empty()) {
				bad("has no name after the dot");
				continue;
			}
			const auto type = IniLower(section.Text("type", "ambush"));
			if (type != "ambush" && type != "event") {
				bad("type must be ambush or event");
				continue;
			}
			pack.event = type == "event";
			const auto trigger = IniLower(section.Text("trigger", "ambush"));
			if (trigger != "ambush" && trigger != "always") {
				bad("trigger must be ambush or always");
				continue;
			}
			pack.always = trigger == "always";
			pack.peaceful = !section.Flag("hostile", true);
			pack.once = section.Flag("once", false);
			pack.canRun = section.Flag("canRun", true);
			pack.enabled = section.Flag("enabled", true);
			pack.chance = std::clamp(section.Number("chance", 100.0f), 0.0f, 100.0f);
			pack.priority = static_cast<int>(section.Number("priority", 0.0f));
			pack.runChance = static_cast<int>(std::clamp(section.Number("runChance", -1.0f), -1.0f, 100.0f));
			pack.title = section.Text("title");
			pack.text = section.Text("text");
			pack.stopLabel = section.Text("stopLabel");
			pack.continueLabel = section.Text("continueLabel");
			const auto when = IniLower(section.Text("time", "any"));
			if (when != "any" && when != "day" && when != "night") {
				bad("time must be any, day or night");
				continue;
			}
			pack.night = when == "any" ? -1 : (when == "night" ? 1 : 0);
			pack.minLevel = static_cast<int>(section.Number("minLevel", 0.0f));
			pack.maxLevel = static_cast<int>(section.Number("maxLevel", 0.0f));
			pack.worldspace = section.Text("worldspace");
			pack.quest = section.Text("quest");
			pack.minStage = static_cast<int>(section.Number("minStage", -1.0f));
			pack.maxStage = static_cast<int>(section.Number("maxStage", -1.0f));
			bool ok = true;
			for (const auto& [key, value] : section.values) {
				if (key == "actor") {
					auto actor = ParseActor(value);
					if (!actor.spec.empty()) pack.actors.push_back(std::move(actor));
				} else if (key == "global") {
					PackCondition condition;
					if (ParseGlobal(value, condition)) pack.globals.push_back(std::move(condition));
					else {
						bad("cannot read the condition '" + value + "' (write it as GlobalEditorID >= 1)");
						ok = false;
					}
				}
			}
			if (const auto* area = section.Find("area")) {
				float x = 0, y = 0, radius = 0;
				char* end = nullptr;
				const char* at = area->c_str();
				x = std::strtof(at, &end);
				if (end != at && *end == ',') {
					y = std::strtof(at = end + 1, &end);
					if (end != at && *end == ',') radius = std::strtof(at = end + 1, &end);
				}
				if (radius > 0.0f) {
					pack.hasArea = true;
					pack.x = x, pack.y = y, pack.radius = radius;
				} else {
					bad("area must be x, y, radius");
					ok = false;
				}
			}
			if (!pack.event && pack.actors.empty()) {
				bad("an ambush needs at least one actor line");
				ok = false;
			}
			if (ok) out.push_back(std::move(pack));
		}
		return out;
	}

	bool Compare(float a_left, int a_op, float a_right)
	{
		switch (a_op) {
		case 0: return a_left == a_right;
		case 1: return a_left != a_right;
		case 2: return a_left < a_right;
		case 3: return a_left <= a_right;
		case 4: return a_left > a_right;
		default: return a_left >= a_right;
		}
	}

	bool FitsTrip(const PackEncounter& a_pack, const PackContext& a_context)
	{
		if (!a_pack.enabled) return false;
		if (!a_pack.always && !a_context.ambushRolled) return false;
		if (a_pack.night >= 0 && (a_pack.night == 1) != a_context.night) return false;
		if (a_pack.minLevel > 0 && a_context.level < a_pack.minLevel) return false;
		if (a_pack.maxLevel > 0 && a_context.level > a_pack.maxLevel) return false;
		if (a_pack.hasArea && std::hypot(a_context.x - a_pack.x, a_context.y - a_pack.y) > a_pack.radius) return false;
		return true;
	}

	int PickPack(const std::vector<const PackEncounter*>& a_candidates, std::mt19937& a_rng)
	{
		std::vector<int> order(a_candidates.size());
		for (std::size_t i = 0; i < order.size(); ++i) order[i] = static_cast<int>(i);
		std::shuffle(order.begin(), order.end(), a_rng);
		std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return a_candidates[a]->priority > a_candidates[b]->priority; });
		std::uniform_real_distribution<float> roll(0.0f, 100.0f);
		for (const int i : order) {
			if (roll(a_rng) < a_candidates[i]->chance) return i;
		}
		return -1;
	}

	int RunChance(const std::vector<Threat>& a_enemies, int a_base, bool a_night)
	{
		bool fast = false, large = false, huge = false, dragon = false;
		for (const auto& enemy : a_enemies) {
			fast = fast || enemy.fast;
			large = large || enemy.large;
			huge = huge || enemy.huge;
			dragon = dragon || enemy.dragon;
		}
		int chance = a_base;
		if (fast) chance -= 25;
		if (huge) chance -= 35;
		else if (large) chance -= 20;
		if (a_enemies.size() > 2) chance -= std::min(20, 4 * static_cast<int>(a_enemies.size() - 2));
		if (a_night) chance -= 10;
		if (dragon) chance = std::min(chance, 15);
		return std::clamp(chance, 5, 95);
	}
}
