#pragma once

// In-game settings and the road recorder through SKSE Menu Framework (optional dependency).
namespace Menu
{
	// Safe to call more than once. Call on kPostLoad (all plugins are loaded by then) and again on kDataLoaded.
	void Register();
}
