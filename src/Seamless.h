#pragma once

// Lets the map journey replace the loading screen: the game is unpaused behind the world map and the
// player is moved to the destination while the map still covers the screen, so the area streams in during
// the animation. Main thread only.

namespace Seamless
{
	// Patches the few engine routines that misbehave with the world running under the map (once, on load).
	void Install();

	// Why this trip needs a loading screen; nullptr if it does not (same open worldspace, on foot).
	[[nodiscard]] const char* Refusal(RE::TESObjectREFR* a_landing);

	// Gets a seated player (carriage) up behind the map. Call until it returns true, then Depart.
	[[nodiscard]] bool StandUp(RE::MapMenu* a_map);

	// Unpauses the game behind the map and moves the player to the landing reference.
	void Depart(RE::MapMenu* a_map, RE::ObjectRefHandle a_landing);

	// Once the area is there the world is paused again, so nothing can happen to the player before the
	// map closes; Release lets it run for the arrival.
	void Hold(RE::MapMenu* a_map);
	void Release(RE::MapMenu* a_map);

	// Every frame while the map is up: holds the player in place until the area has loaded.
	void Tick();

	[[nodiscard]] bool  Departed();
	[[nodiscard]] bool  Ready();
	[[nodiscard]] float SecondsSinceDeparture();

	// Hands the player back to the game. If the area never loaded, the engine moves them (loading screen).
	void Finish();

	// Call right before asking the map to close.
	void Closing(RE::MapMenu* a_map);

	// Drop everything without finishing (a game is being loaded).
	void Abort();
}
