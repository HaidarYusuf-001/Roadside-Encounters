#pragma once

// What happens at the ambush point: spawning the planned group, starting combat once the actors are ready
// and the temporary immunity of the player and followers.

#include "Pool.h"

namespace Encounter
{
	struct Plan
	{
		std::vector<Pool::Member> enemies;  // one entry per enemy
		std::vector<fta::Point>   spots;    // same size or larger
		float                     faceTo_x{ 0 }, faceTo_y{ 0 };
		bool                      peaceful{ false };  // they are not sent into combat
	};

	[[nodiscard]] std::vector<RE::Actor*> Followers(RE::PlayerCharacter* a_player);

	// Returns how many were spawned.
	int Spawn(RE::PlayerCharacter* a_player, const Plan& a_plan);

	// The enemies of the last Spawn.
	[[nodiscard]] const std::vector<RE::ObjectRefHandle>& Spawned();

	void BeginImmunity(RE::PlayerCharacter* a_player);
	void EndImmunity();
	// Keeps a running immunity from running out (while the area is still loading).
	void ExtendImmunity();

	// Every frame on the main thread.
	void Tick(RE::PlayerCharacter* a_player);
	// Before another save is loaded: forget everything without touching the script engine.
	void Revert();

	// Co-save, so that a save made during the immunity does not keep followers immune forever.
	void Save(SKSE::SerializationInterface* a_intfc);
	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_length);
}
