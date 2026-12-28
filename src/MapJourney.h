#pragma once

// Optional: instead of going straight to the loading screen, the world map stays open and a marker walks
// the planned route while the map camera follows it. The game's own confirmation is held back until the
// marker arrives, so nothing about the travel itself changes. Main thread only.

namespace MapJourney
{
	struct Plan
	{
		std::vector<RE::NiPoint3> path;        // along the road; ends at the destination or the encounter point
		RE::FormID                world{ 0 };  // worldspace the path lies in; the map must be showing it
		bool                      encounter{ false };
		float                     seconds{ 8.0f };
	};

	// Carries out the held-back confirmation.
	using Proceed = void (*)(RE::FastTravelConfirmCallback*, std::uint8_t);

	void Install();

	// Takes over the confirmation. False if the animation cannot run; the caller then travels as usual.
	bool Begin(RE::FastTravelConfirmCallback* a_callback, std::uint8_t a_button, Proceed a_proceed, Plan a_plan);

	// True from Begin until the held-back confirmation has run.
	[[nodiscard]] bool Active();

	// Forget the journey without travelling (the map was closed by something else, or a game is loading).
	void Discard();
}
