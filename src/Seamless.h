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

	// Unpauses the game behind the map and moves the player to the landing reference.
	void Depart(RE::MapMenu* a_map, RE::ObjectRefHandle a_landing);

	// Every frame while the map is up: holds the player in place until the area has loaded.
	void Tick();

	[[nodiscard]] bool  Departed();
	[[nodiscard]] bool  Ready();
	[[nodiscard]] float SecondsSinceDeparture();

	// Hands the player back to the game. If the area never loaded, the engine moves them (loading screen).
	void Finish();

	// Drop everything without finishing (a game is being loaded).
	void Abort();
}
