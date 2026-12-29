#pragma once

// Works the world map through the game's own control handlers, as if the player used the mouse wheel or
// the stick, so that everything the map does when its camera is moved happens as usual. Main thread only.

namespace MapControls
{
	// One notch of the mouse wheel.
	void Zoom(RE::MapMenu* a_map, bool a_in);

	// The pan stick, each axis -1..1 (right and up are positive).
	void Pan(RE::MapMenu* a_map, float a_x, float a_y);
}
