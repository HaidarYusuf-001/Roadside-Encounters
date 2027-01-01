#pragma once

// Roadside Encounters - C++ API, version 1. Copy this file into your SKSE plugin. MIT licence: you may use
// it in a plugin under any licence.
//
//   if (auto* rse = RoadsideEncounters::Request()) rse->ForceNextEncounter("MyMod.Courier");
//
// Ask after SKSE's kPostPostLoad message. ModEvents are sent through SKSE's ModCallbackEvent source.

#include <cstdint>

namespace RoadsideEncounters
{
	// Parts of the journey screen another plugin can take over (SetUiHidden).
	enum UiPart : std::uint32_t
	{
		kUiSpotlight = 1,
		kUiPanel = 2,  // the Run/Fight (Stop/Continue) panel; the keys keep working
		kUiClock = 4,
		kUiNeeds = 8,  // no longer drawn (kept so the numbers stay)
	};

	struct Interface
	{
		std::uint32_t version;  // 1
		bool (*SetEncounterEnabled)(const char* a_id, bool a_enabled);  // false: no such encounter
		bool (*ForceNextEncounter)(const char* a_id);                   // "" = an ordinary ambush
		void (*SetNextTripSafe)();
		bool (*IsJourneyActive)();
		bool (*IsEncounterDone)(const char* a_id);
		void (*ResetEncounter)(const char* a_id);
		void (*SetUiHidden)(std::uint32_t a_parts);  // a mask of UiPart; 0 shows everything again
	};

#ifdef _WINDOWS_
	inline const Interface* Request(std::uint32_t a_version = 1)
	{
		using Fn = const Interface* (*)(std::uint32_t);
		const auto module = ::GetModuleHandleW(L"RoadsideEncounters.dll");
		const auto fn = module ? reinterpret_cast<Fn>(::GetProcAddress(module, "RequestRoadsideEncountersAPI")) : nullptr;
		return fn ? fn(a_version) : nullptr;
	}
#endif
}
