#pragma once

// Fast travel interception. A trip is planned BEFORE the engine's loading screen:
//   * map travel        - FastTravelConfirmCallback (the "travel to ...?" confirmation)
//   * carriages, mods   - the Game.FastTravel Papyrus native
//   * anything else     - PositionPlayerEvent::kPre with a fast travel marker
// When an ambush is rolled, the destination's landing reference is moved onto the road for the duration of
// that one transition and put back on arrival. There is never a second teleport.

#include "Settings.h"

namespace Travel
{
	struct Status
	{
		std::string lastPlan;
		std::string state;
		bool        redirectDisabled{ false };
		bool        scriptHook{ false };
		bool        skyAbove{ false };  // SeamlessFastTravel.dll is loaded
	};

	void Install();  // main thread, after data is loaded; safe to call again
	void Reset();    // after a game was loaded or started

	void ReloadSettingsFromIni();
	void ApplySettings(Settings a_new, bool a_save);
	void RebuildRoads();  // any thread

	void OnFastTravelEnd(float a_hours);  // any thread

	[[nodiscard]] Status GetStatus();  // any thread

	// SKSE co-save callbacks
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc);
	void Revert(SKSE::SerializationInterface* a_intfc);
}
