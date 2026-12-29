#pragma once

// Optional: the world map stays open and a marker walks the planned route while the map camera follows it
// and the road ahead is drawn. Where possible the player is moved behind the map meanwhile (see Seamless),
// which replaces the loading screen; otherwise the game's own confirmation is held back until the marker
// arrives. Main thread only.

namespace MapJourney
{
	struct Plan
	{
		std::vector<RE::NiPoint3> path;        // the whole road to the destination
		std::size_t               stop{ 0 };   // index where the marker stops (the destination or the encounter point)
		RE::FormID                world{ 0 };  // worldspace the path lies in; the map must be showing it
		bool                      encounter{ false };
		float                     seconds{ 8.0f };
		int                       zoomOut{ 3 };  // fixed zoom: wheel notches back from the closest view

		// Travel without a loading screen: where to put the player, and what to run after arriving.
		bool                seamless{ false };
		RE::ObjectRefHandle landing;
		void (*arrived)(bool a_loaded){ nullptr };  // runs while the screen is black
	};

	// Carries out the held-back confirmation.
	using Proceed = void (*)(RE::FastTravelConfirmCallback*, std::uint8_t);

	void Install();

	// Takes over the confirmation. False if the animation cannot run; the caller then travels as usual.
	bool Begin(RE::FastTravelConfirmCallback* a_callback, std::uint8_t a_button, Proceed a_proceed, Plan a_plan);

	// True from Begin until the held-back confirmation has run.
	[[nodiscard]] bool Active();

	// The map was closed by something else: if the player has already been moved the arrival is completed
	// and true is returned.
	bool Interrupted();

	// Forget the journey without travelling (the map was closed by something else, or a game is loading).
	void Discard();
}
