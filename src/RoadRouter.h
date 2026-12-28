#pragma once

// Route search and position queries on the road database. Pure C++ (no game types).
//
// The route is an A* search on 256-unit blocks of walkable ground in which roads are much cheaper than
// open terrain. It therefore follows roads wherever they exist and crosses small gaps (a ford, an
// unpainted stretch, a cell seam) instead of failing like a graph made only of road lines.

#include <cstdint>
#include <optional>
#include <vector>

#include "RoadDatabase.h"

namespace fta
{
	struct Point
	{
		float x{ 0 }, y{ 0 }, z{ 0 };
	};

	struct RoutePoint
	{
		Point pos;
		float along{ 0.0f };  // distance from the start of the route
		bool  road{ false };
	};

	struct Route
	{
		std::vector<RoutePoint> points;
		float                   length{ 0.0f };
		float                   roadLength{ 0.0f };
	};

	struct RouteOptions
	{
		float         offRoadCost{ 4.0f };
		float         heuristicWeight{ 1.2f };  // > 1 trades a little optimality for speed
		std::uint32_t maxExpansions{ 8'000'000 };  // longest trips need a few million
	};

	[[nodiscard]] std::optional<Route> FindRoute(const World& a_world, const Point& a_from, const Point& a_to, const RouteOptions& a_options = {});

	// Heading (Skyrim yaw, 0 = north, clockwise) of the route at point index.
	[[nodiscard]] float HeadingAt(const Route& a_route, std::size_t a_index);
	[[nodiscard]] std::size_t IndexAt(const Route& a_route, float a_along);
	// Route point closest to a position; returns the 2D distance.
	float Closest(const Route& a_route, const Point& a_position, std::size_t& a_index);

	struct SpotRequest
	{
		Point center;
		float minRadius{ 0.0f };
		float maxRadius{ 384.0f };
		bool  requireRoad{ true };
		int   openNeighbours{ 8 };     // how many of the 8 surrounding samples must be walkable (clearance)
		float maxHeightDelta{ 600.0f };  // relative to center.z
	};

	// Nearest dry, flat, open sample that satisfies the request.
	[[nodiscard]] std::optional<Point> FindSpot(const World& a_world, const SpotRequest& a_request, const std::vector<Point>& a_avoid = {}, float a_avoidDistance = 0.0f);

	// Placed actors within a radius (2D).
	[[nodiscard]] std::vector<PlacedActor> ActorsNear(const World& a_world, const Point& a_center, float a_radius);
}
