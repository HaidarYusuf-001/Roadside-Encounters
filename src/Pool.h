#pragma once

// Decides WHO ambushes. The candidates are the hostile actors that the active plugins (vanilla and mods)
// place around the ambush point, so the group matches the habitat and region without loading any cell.
// Their leveled templates are resolved by the engine at spawn time, so mods that edit leveled lists
// (new bandit kinds, new creatures) are picked up automatically.

#include <optional>

#include "PackRules.h"
#include "RoadRouter.h"

namespace Pool
{
	enum class Category
	{
		Human,
		Animal,
		Undead,
		Daedra,
		Dragon,
		Other
	};
	[[nodiscard]] const char* ToString(Category a_cat);

	struct Member
	{
		RE::FormID base{ 0 };  // a TESNPC or a leveled actor list
		Category   cat{ Category::Other };
		std::string name;
		fta::Threat threat;  // how hard it is to run from
	};

	struct Request
	{
		fta::Point    center;
		bool          night{ false };
		std::uint16_t playerLevel{ 1 };
		int           count{ 2 };
	};

	// Empty when nothing eligible lives in this worldspace and no fallback is configured.
	[[nodiscard]] std::vector<Member> Choose(const fta::Database& a_db, const fta::World& a_world, const Request& a_request, std::mt19937& a_rng);

	// "Plugin.esp|0x123456", or an editor ID where the game keeps it.
	[[nodiscard]] RE::TESForm* Lookup(const std::string& a_spec);
	// An NPC or leveled NPC as a group member; nothing for any other form.
	[[nodiscard]] std::optional<Member> Describe(RE::TESForm* a_form);

	// Forget cached per-NPC analysis (after settings or a load).
	void Reset();
}
