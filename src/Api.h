#pragma once

// Everything other mods can do with this one: encounter files in
// Data/SKSE/Plugins/RoadsideEncounters/Encounters/*.ini, the Papyrus script RoadsideEncounters, ModEvents
// and the C++ interface in include/RoadsideEncountersAPI.h. Thread safe unless noted.

#include <optional>
#include <random>
#include <string>
#include <vector>

#include "PackRules.h"
#include "Pool.h"

namespace Api
{
	constexpr int kVersion = 1;

	// ModEvent names.
	constexpr const char* kEncounterStarted = "RSE_EncounterStarted";  // strArg id ("" random), numArg enemies
	constexpr const char* kEncounterEscaped = "RSE_EncounterEscaped";  // strArg id
	constexpr const char* kEventChoice = "RSE_EventChoice";            // strArg id, numArg 1 stop, 0 continue
	constexpr const char* kJourneyStarted = "RSE_JourneyStarted";      // numArg seconds
	constexpr const char* kJourneyEnded = "RSE_JourneyEnded";

	void Install();    // once, at plugin load: registers the Papyrus functions
	void LoadPacks();  // main thread, after data is loaded

	// An encounter from a file, ready to be used on a trip.
	struct Chosen
	{
		std::string               id, title, text, stopLabel, continueLabel;
		bool                      event{ false };
		bool                      peaceful{ false };
		bool                      canRun{ true };
		int                       runChance{ -1 };
		std::vector<Pool::Member> actors;  // one entry per actor
	};

	// Main thread. The one asked for by ForceNextEncounter, else one whose conditions fit and whose chance
	// came up. a_hasScreen: events need the journey screen.
	[[nodiscard]] std::optional<Chosen> Choose(const fta::PackContext& a_context, RE::TESWorldSpace* a_world, bool a_hasScreen, std::mt19937& a_rng);

	[[nodiscard]] bool Forced();    // ForceNextEncounter is waiting for a trip
	void ClearForced();             // it has had its trip
	[[nodiscard]] bool TakeSafe();  // SetNextTripSafe, used up by this call
	void MarkDone(const std::string& a_id);
	void Send(const char* a_event, const std::string& a_text, float a_number);

	void SetJourneyActive(bool a_active);  // also sends the journey events
	[[nodiscard]] std::uint32_t HiddenUi();

	void Save(SKSE::SerializationInterface* a_intfc);
	bool Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_length);
	void Revert();
}
