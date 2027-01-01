#pragma once

// Travel-pack mods (Journeyman) take a pack when a fast travel ends. A hired carriage is not the player's own
// journey: what was carried when the ride started is still carried when it is over. Main thread only.

namespace TravelPass
{
	void Begin(RE::PlayerCharacter* a_player);  // a carriage ride starts
	void Ended();                               // it arrived (or was given up); watched a little longer
	void Tick(RE::PlayerCharacter* a_player);   // hands back whatever was taken
	void Revert();
}
