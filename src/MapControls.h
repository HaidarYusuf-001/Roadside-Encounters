#pragma once

// Works the world map through the game's own control handlers, as if the player used the mouse wheel. Main thread only.

namespace MapControls
{
	// The mouse wheel: a_amount of 1 is one notch.
	void Zoom(RE::MapMenu* a_map, bool a_in, float a_amount = 1.0f);
}
