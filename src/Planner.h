#pragma once

// Encounter decisions that do not need the game: chance, where on the road, where the enemies stand and
// which of the candidate enemies form one group. Kept free of game types so it can be unit tested.

#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "RoadRouter.h"

namespace fta
{
	[[nodiscard]] bool IsNightHour(float a_hour, float a_nightStart, float a_nightEnd);

	struct ChanceInput
	{
		float chanceDay{ 20.0f };
		float chanceNight{ 35.0f };
		bool  night{ false };
		bool  longerTripsRiskier{ true };
		float routeLength{ 0.0f };
		int   followers{ 0 };
		float followerBonus{ 0.0f };  // percentage points per follower (0 = feature off)
		float campBonus{ 0.0f };      // percentage points (0 = no camp / feature off)
	};
	[[nodiscard]] float ComputeChance(const ChanceInput& a_in);  // 0..100

	// Whether a race or creature name contains one of the words. Names are split at spaces, symbols, digits
	// and capital letters ("MudcrabRace" is "mudcrab", "race"); "fish" and "crab" also match as word endings.
	[[nodiscard]] bool NameHasWord(std::string_view a_name, const std::vector<std::string>& a_words);

	// A circle in which no ambush may happen (cities, towns, villages).
	struct Zone
	{
		float x{ 0 }, y{ 0 }, radius{ 0 };
	};

	struct AmbushPoint
	{
		std::size_t index{ 0 };  // route point
		float       along{ 0.0f };
		Point       landing;     // where the player arrives: dry, open, on the road
		float       heading{ 0.0f };
	};

	// Picks a road point between the two fractions of the route, outside safe zones. a_preferredAlong
	// (a camp next to the road) is used when given. Empty if the route has no usable road.
	[[nodiscard]] std::optional<AmbushPoint> PickAmbush(const World& a_world, const Route& a_route, float a_minFraction, float a_maxFraction,
		const std::vector<Zone>& a_safe, std::optional<float> a_preferredAlong, std::mt19937& a_rng);

	// Enemy positions ahead of and behind the player along the road, all on walkable ground.
	[[nodiscard]] std::vector<Point> PickSpawnSpots(const World& a_world, const Route& a_route, const AmbushPoint& a_ambush, int a_count, std::mt19937& a_rng);

	struct GroupCandidate
	{
		std::uint32_t              id{ 0 };
		int                        category{ 0 };
		float                      weight{ 1.0f };
		std::vector<std::uint32_t> allegiances;  // factions that make two candidates allies
	};

	// One encounter group: a weighted leader, then members that will not fight each other (shared faction).
	// Returns a_count ids (repeats allowed), empty if there is no candidate.
	[[nodiscard]] std::vector<std::uint32_t> ComposeGroup(const std::vector<GroupCandidate>& a_candidates, int a_count, std::mt19937& a_rng);
}
