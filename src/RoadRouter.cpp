#include "RoadRouter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <memory>
#include <queue>

namespace fta
{
	namespace
	{
		constexpr int   kBlocks = kSamples / 2;  // 16 x 16 blocks per cell
		constexpr float kBlockSize = kSampleSize * 2;
		constexpr int   kDX[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
		constexpr int   kDY[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };

		int FloorDiv(int a, int b)
		{
			return a >= 0 ? a / b : -((-a + b - 1) / b);
		}

		struct BlockInfo
		{
			float cost{ 0.0f };  // 0 = not traversable (no data)
			float z{ 0.0f };
			bool  road{ false };
		};

		struct SearchCell
		{
			std::array<BlockInfo, kBlocks * kBlocks>    info;
			std::array<float, kBlocks * kBlocks>        g;
			std::array<std::uint8_t, kBlocks * kBlocks> from;    // direction used to get here, 8 = start
			std::array<std::uint8_t, kBlocks * kBlocks> closed;
		};

		struct Search
		{
			const World&                                                   world;
			const RouteOptions&                                            options;
			std::unordered_map<std::uint64_t, std::unique_ptr<SearchCell>> cells;

			SearchCell* Cell(int cx, int cy)
			{
				const auto key = CellKey(cx, cy);
				if (const auto it = cells.find(key); it != cells.end()) return it->second.get();
				std::unique_ptr<SearchCell> made;
				if (const auto* cell = world.Find(cx, cy)) {
					made = std::make_unique<SearchCell>();
					made->g.fill(std::numeric_limits<float>::max());
					made->from.fill(8);
					made->closed.fill(0);
					for (int by = 0; by < kBlocks; ++by) {
						for (int bx = 0; bx < kBlocks; ++bx) made->info[static_cast<std::size_t>(by * kBlocks + bx)] = Classify(*cell, bx, by);
					}
				}
				return cells.emplace(key, std::move(made)).first->second.get();
			}

			BlockInfo Classify(const fta::Cell& cell, int bx, int by) const
			{
				bool  road = false, walk = false, assumed = false, water = false, data = false;
				float roadZ = 0, walkZ = 0, otherZ = 0;
				for (int j = 0; j < 2; ++j) {
					for (int i = 0; i < 2; ++i) {
						const auto s = static_cast<std::size_t>((by * 2 + j) * kSamples + bx * 2 + i);
						const auto f = cell.flags[s];
						const auto z = static_cast<float>(cell.z[s]) * kZScale;
						if (f & kHasData) {
							data = true;
							otherZ = z;
						}
						if (IsRoadSample(f)) {
							road = true;
							roadZ = z;
						}
						if ((f & kWalk) && !(f & kWater)) {
							walk = true;
							walkZ = z;
						}
						if ((f & kAssumed) && !(f & kWater)) {
							assumed = true;
							walkZ = z;
						}
						if (f & kWater) water = true;
					}
				}
				if (road) return { 1.0f, roadZ, true };
				if (walk) return { options.offRoadCost, walkZ, false };
				if (assumed) return { options.offRoadCost + 1.0f, walkZ, false };
				if (water) return { options.offRoadCost * 2.0f, otherZ, false };
				// Blocked ground is a last-resort connector so that a small hole never disconnects a route.
				if (data) return { 30.0f, otherZ, false };
				return {};
			}
		};

		struct Node
		{
			float f;
			int   bx, by;
			bool  operator>(const Node& o) const { return f > o.f; }
		};

		bool Locate(Search& s, int bx, int by, SearchCell*& cell, std::size_t& index)
		{
			const int cx = FloorDiv(bx, kBlocks), cy = FloorDiv(by, kBlocks);
			cell = s.Cell(cx, cy);
			index = static_cast<std::size_t>((by - cy * kBlocks) * kBlocks + (bx - cx * kBlocks));
			return cell != nullptr;
		}

		// Nearest traversable block to a position (roads and walkable ground before blocked ground).
		bool SnapBlock(Search& s, const Point& p, int& outX, int& outY)
		{
			const int bx = static_cast<int>(std::floor(p.x / kBlockSize));
			const int by = static_cast<int>(std::floor(p.y / kBlockSize));
			for (const float limit : { s.options.offRoadCost * 2.0f, 100.0f }) {
				for (int radius = 0; radius <= 40; ++radius) {
					int best = std::numeric_limits<int>::max();
					for (int dy = -radius; dy <= radius; ++dy) {
						for (int dx = -radius; dx <= radius; ++dx) {
							if (std::max(std::abs(dx), std::abs(dy)) != radius) continue;
							SearchCell* cell;
							std::size_t i;
							if (!Locate(s, bx + dx, by + dy, cell, i)) continue;
							const auto cost = cell->info[i].cost;
							if (cost > 0 && cost <= limit && dx * dx + dy * dy < best) {
								best = dx * dx + dy * dy;
								outX = bx + dx;
								outY = by + dy;
							}
						}
					}
					if (best != std::numeric_limits<int>::max()) return true;
				}
			}
			return false;
		}
	}

	std::optional<Route> FindRoute(const World& a_world, const Point& a_from, const Point& a_to, const RouteOptions& a_options)
	{
		Search search{ a_world, a_options, {} };
		int    sx, sy, tx, ty;
		if (!SnapBlock(search, a_from, sx, sy) || !SnapBlock(search, a_to, tx, ty)) return std::nullopt;

		auto heuristic = [&](int bx, int by) {
			const float dx = static_cast<float>(bx - tx), dy = static_cast<float>(by - ty);
			return std::sqrt(dx * dx + dy * dy) * kBlockSize * a_options.heuristicWeight;
		};
		std::priority_queue<Node, std::vector<Node>, std::greater<Node>> open;
		{
			SearchCell* cell;
			std::size_t i;
			Locate(search, sx, sy, cell, i);
			cell->g[i] = 0.0f;
			open.push({ heuristic(sx, sy), sx, sy });
		}
		std::uint32_t expanded = 0;
		bool          found = false;
		while (!open.empty()) {
			const auto node = open.top();
			open.pop();
			SearchCell* cell;
			std::size_t i;
			Locate(search, node.bx, node.by, cell, i);
			if (cell->closed[i]) continue;
			cell->closed[i] = 1;
			if (node.bx == tx && node.by == ty) {
				found = true;
				break;
			}
			if (++expanded > a_options.maxExpansions) break;
			const auto here = cell->info[i];
			const auto g = cell->g[i];
			for (int d = 0; d < 8; ++d) {
				const int   nx = node.bx + kDX[d], ny = node.by + kDY[d];
				SearchCell* next;
				std::size_t j;
				if (!Locate(search, nx, ny, next, j) || next->closed[j]) continue;
				const auto& info = next->info[j];
				if (info.cost <= 0) continue;
				float       step = ((d & 1) ? kBlockSize * 1.41421356f : kBlockSize) * info.cost;
				const float dz = std::fabs(info.z - here.z);
				if (dz > 220.0f) step *= 1.0f + (dz - 220.0f) / 50.0f;  // cliffs
				if (g + step < next->g[j]) {
					next->g[j] = g + step;
					next->from[j] = static_cast<std::uint8_t>(d);
					open.push({ g + step + heuristic(nx, ny), nx, ny });
				}
			}
		}
		if (!found) return std::nullopt;

		Route route;
		int   bx = tx, by = ty;
		for (;;) {
			SearchCell* cell;
			std::size_t i;
			Locate(search, bx, by, cell, i);
			const auto& info = cell->info[i];
			route.points.push_back({ { (static_cast<float>(bx) + 0.5f) * kBlockSize, (static_cast<float>(by) + 0.5f) * kBlockSize, info.z }, 0.0f, info.road });
			const auto d = cell->from[i];
			if (d >= 8) break;
			bx -= kDX[d];
			by -= kDY[d];
		}
		std::reverse(route.points.begin(), route.points.end());
		for (std::size_t k = 1; k < route.points.size(); ++k) {
			const auto& a = route.points[k - 1];
			auto&       b = route.points[k];
			const float step = std::hypot(b.pos.x - a.pos.x, b.pos.y - a.pos.y);
			b.along = a.along + step;
			if (a.road && b.road) route.roadLength += step;
		}
		route.length = route.points.back().along;
		return route;
	}

	float HeadingAt(const Route& a_route, std::size_t a_index)
	{
		if (a_route.points.size() < 2) return 0.0f;
		const auto n = a_route.points.size() - 1;
		const auto a = a_index >= 3 ? std::min(a_index - 3, n) : 0;
		const auto b = std::min(a_index + 3, n);
		const auto& p = a_route.points[a].pos;
		const auto& q = a_route.points[b].pos;
		return std::atan2(q.x - p.x, q.y - p.y);
	}

	std::size_t IndexAt(const Route& a_route, float a_along)
	{
		if (a_route.points.empty()) return 0;
		const auto it = std::lower_bound(a_route.points.begin(), a_route.points.end(), a_along,
			[](const RoutePoint& p, float v) { return p.along < v; });
		return it == a_route.points.end() ? a_route.points.size() - 1 : static_cast<std::size_t>(it - a_route.points.begin());
	}

	float Closest(const Route& a_route, const Point& a_position, std::size_t& a_index)
	{
		float best = std::numeric_limits<float>::max();
		a_index = 0;
		for (std::size_t i = 0; i < a_route.points.size(); ++i) {
			const float d = std::hypot(a_route.points[i].pos.x - a_position.x, a_route.points[i].pos.y - a_position.y);
			if (d < best) {
				best = d;
				a_index = i;
			}
		}
		return best;
	}

	std::optional<Point> FindSpot(const World& a_world, const SpotRequest& a_request, const std::vector<Point>& a_avoid, float a_avoidDistance)
	{
		const int gx0 = static_cast<int>(std::floor((a_request.center.x - a_request.maxRadius) / kSampleSize));
		const int gx1 = static_cast<int>(std::floor((a_request.center.x + a_request.maxRadius) / kSampleSize));
		const int gy0 = static_cast<int>(std::floor((a_request.center.y - a_request.maxRadius) / kSampleSize));
		const int gy1 = static_cast<int>(std::floor((a_request.center.y + a_request.maxRadius) / kSampleSize));

		auto sample = [&](int gx, int gy, std::uint8_t& f, float& z) {
			const int   cx = FloorDiv(gx, kSamples), cy = FloorDiv(gy, kSamples);
			const auto* cell = a_world.Find(cx, cy);
			if (!cell) return false;
			const auto s = static_cast<std::size_t>((gy - cy * kSamples) * kSamples + (gx - cx * kSamples));
			f = cell->flags[s];
			z = static_cast<float>(cell->z[s]) * kZScale;
			return true;
		};

		std::optional<Point> best;
		float                bestDistance = std::numeric_limits<float>::max();
		for (int gy = gy0; gy <= gy1; ++gy) {
			for (int gx = gx0; gx <= gx1; ++gx) {
				const Point p{ (static_cast<float>(gx) + 0.5f) * kSampleSize, (static_cast<float>(gy) + 0.5f) * kSampleSize, 0.0f };
				const float d = std::hypot(p.x - a_request.center.x, p.y - a_request.center.y);
				if (d > a_request.maxRadius || d < a_request.minRadius || d >= bestDistance) continue;
				std::uint8_t f;
				float        z;
				if (!sample(gx, gy, f, z) || !IsWalkSample(f)) continue;
				if (a_request.requireRoad && !IsRoadSample(f)) continue;
				// Terrain steepness only matters where no navmesh vouches for the spot.
				if (!(f & kWalk) && (f & kSteep)) continue;
				if (std::fabs(z - a_request.center.z) > a_request.maxHeightDelta) continue;
				int open = 0;
				for (int k = 0; k < 8; ++k) {
					std::uint8_t nf;
					float        nz;
					if (sample(gx + kDX[k], gy + kDY[k], nf, nz) && IsWalkSample(nf) && std::fabs(nz - z) <= 128.0f) ++open;
				}
				if (open < a_request.openNeighbours) continue;
				if (std::any_of(a_avoid.begin(), a_avoid.end(), [&](const Point& o) { return std::hypot(o.x - p.x, o.y - p.y) < a_avoidDistance; })) continue;
				best = Point{ p.x, p.y, z };
				bestDistance = d;
			}
		}
		return best;
	}

	std::vector<PlacedActor> ActorsNear(const World& a_world, const Point& a_center, float a_radius)
	{
		std::vector<PlacedActor> out;
		const int                x0 = static_cast<int>(std::floor((a_center.x - a_radius) / kCellSize));
		const int                x1 = static_cast<int>(std::floor((a_center.x + a_radius) / kCellSize));
		const int                y0 = static_cast<int>(std::floor((a_center.y - a_radius) / kCellSize));
		const int                y1 = static_cast<int>(std::floor((a_center.y + a_radius) / kCellSize));
		for (int cy = y0; cy <= y1; ++cy) {
			for (int cx = x0; cx <= x1; ++cx) {
				const auto it = a_world.actors.find(CellKey(cx, cy));
				if (it == a_world.actors.end()) continue;
				for (const auto& a : it->second) {
					if (std::hypot(a.x - a_center.x, a.y - a_center.y) <= a_radius) out.push_back(a);
				}
			}
		}
		return out;
	}
}
