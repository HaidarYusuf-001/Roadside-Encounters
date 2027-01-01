#pragma once

// Optional: the world map stays open and a marker walks the planned route while the map camera follows it
// and the road ahead is drawn. Where possible the player is moved behind the map meanwhile (see Seamless),
// which replaces the loading screen; otherwise the game's own confirmation is held back until the marker
// arrives. Main thread only.

namespace MapJourney
{
	// What came of the choice on the journey screen.
	struct Answer
	{
		bool                away{ false };      // the road goes on to the destination
		bool                seamless{ false };  // ... and the player can still be moved behind the map
		RE::ObjectRefHandle landing;
	};

	struct Plan
	{
		std::vector<RE::NiPoint3> path;        // the whole road to the destination
		std::size_t               stop{ 0 };   // index where the marker stops (the destination or the encounter point)
		RE::FormID                world{ 0 };  // worldspace the path lies in; the map must be showing it
		bool                      encounter{ false };
		bool                      carriage{ false };  // a hired cart: drawn as one
		// A reference moved for this trip, and where it really is: its map icon stays there.
		RE::FormID   movedRef{ 0 };
		RE::NiPoint3 movedPos{};
		RE::FormID   movedWorld{ 0 };
		float                     seconds{ 8.0f };
		float                     viewWidth{ 70000.0f };  // fixed zoom: game units across the screen
		bool                      zoom{ true };           // place the camera for that; otherwise only pan

		// Travel without a loading screen: where to put the player, and what to run after arriving.
		bool                seamless{ false };
		RE::ObjectRefHandle landing;
		void (*arrived)(bool a_loaded){ nullptr };  // runs while the screen is black

		// The panel at the stop: run or fight, or stop or continue for an event. Texts left empty come from
		// the theme.
		bool        choice{ false };
		bool        event{ false };
		bool        canRun{ true };
		std::string title, body, stopLabel, continueLabel;
		Answer (*answer)(bool a_moveOn){ nullptr };  // runs as a task

		// The clock, when travel takes time (hours < 0: none).
		float startHour{ 12.0f };
		float hours{ -1.0f };      // to the stop
		float fullHours{ -1.0f };  // to the destination
	};

	// Carries out the held-back travel the ordinary way (only for journeys that are not seamless).
	using Proceed = std::function<void()>;

	void Install();

	// Opens the map and walks on it; a map that is already open is closed and opened anew. If the map
	// cannot be used, a_proceed runs.
	void Open(Plan a_plan, Proceed a_proceed);

	// Every frame of the game: gives up on a map that never opened.
	void Poll();

	// The map is up for a journey (as opposed to still being opened).
	[[nodiscard]] bool Walking();

	// True from Begin until the held-back confirmation has run.
	[[nodiscard]] bool Active();

	// The map was closed by something else: if the player has already been moved the arrival is completed
	// and true is returned.
	bool Interrupted();

	// Forget the journey without travelling (the map was closed by something else, or a game is loading).
	void Discard();
}
