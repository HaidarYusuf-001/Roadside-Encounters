#pragma once

// The encounters other mods add through INI files: what a file may say, and which of them applies to a
// trip. No game types here, so it can be unit tested.

#include <cstdint>
#include <random>
#include <string>
#include <vector>

namespace fta
{
	struct PackActor
	{
		std::string spec;  // "Plugin.esp|0x123456" or an editor ID
		int         count{ 1 };
	};

	struct PackCondition
	{
		std::string name;  // global editor ID, or quest spec
		int         op{ 0 };  // globals: 0 ==, 1 !=, 2 <, 3 <=, 4 >, 5 >=
		float       value{ 0 };
	};

	struct PackEncounter
	{
		std::string            id;
		std::string            file;  // where it came from, for the log
		bool                   event{ false };    // offers Stop or Continue instead of Run or Fight
		bool                   always{ false };   // rolls on every eligible trip, not only when an ambush was rolled
		bool                   peaceful{ false };  // the actors are not sent into combat
		bool                   once{ false };
		bool                   canRun{ true };
		bool                   enabled{ true };
		float                  chance{ 100.0f };  // percent
		int                    priority{ 0 };
		int                    runChance{ -1 };  // -1: worked out from the enemies
		std::string            title, text, stopLabel, continueLabel;
		std::vector<PackActor> actors;

		int         night{ -1 };  // -1 any, 0 day only, 1 night only
		int         minLevel{ 0 }, maxLevel{ 0 };  // 0: no limit
		std::string worldspace;
		bool        hasArea{ false };
		float       x{ 0 }, y{ 0 }, radius{ 0 };
		std::vector<PackCondition> globals;
		std::string quest;
		int         minStage{ -1 }, maxStage{ -1 };
	};

	// Reads every [Encounter.<id>] section. Problems are appended to a_problems and the entry is skipped.
	[[nodiscard]] std::vector<PackEncounter> ParsePack(std::string_view a_text, const std::string& a_file, std::vector<std::string>& a_problems);

	[[nodiscard]] bool Compare(float a_left, int a_op, float a_right);

	struct PackContext
	{
		bool  night{ false };
		int   level{ 1 };
		float x{ 0 }, y{ 0 };
		bool  ambushRolled{ false };
	};

	// The conditions that need no game data: time, level, area, and whether it takes part in this trip.
	[[nodiscard]] bool FitsTrip(const PackEncounter& a_pack, const PackContext& a_context);

	// a_candidates already meet all their conditions. Highest priority first (ties in random order), each rolls
	// its own chance; the first that passes wins. -1: none.
	[[nodiscard]] int PickPack(const std::vector<const PackEncounter*>& a_candidates, std::mt19937& a_rng);

	// ------------------------------------------------------------------ running away
	struct Threat
	{
		bool fast{ false };
		bool large{ false };
		bool huge{ false };
		bool dragon{ false };
	};

	// Percent chance to get away: a_base, less for fast or big enemies, for numbers and at night. 5..95.
	[[nodiscard]] int RunChance(const std::vector<Threat>& a_enemies, int a_base, bool a_night);
}
