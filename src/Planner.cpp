#include "Planner.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace fta
{
	namespace
	{
		float Uniform(std::mt19937& a_rng, float a_min, float a_max)
		{
			return std::uniform_real_distribution<float>(a_min, a_max)(a_rng);
		}

		bool Allied(const GroupCandidate& a, const GroupCandidate& b)
		{
			if (a.id == b.id) return true;
			for (const auto f : a.allegiances) {
				if (std::find(b.allegiances.begin(), b.allegiances.end(), f) != b.allegiances.end()) return true;
			}
			return false;
		}

		const GroupCandidate* Weighted(const std::vector<const GroupCandidate*>& a_list, std::mt19937& a_rng)
		{
			float total = 0.0f;
			for (const auto* c : a_list) total += std::max(0.0f, c->weight);
			if (total <= 0.0f) return nullptr;
			float roll = Uniform(a_rng, 0.0f, total);
			for (const auto* c : a_list) {
				roll -= std::max(0.0f, c->weight);
				if (roll <= 0.0f) return c;
			}
			return a_list.back();
		}
	}

	bool NameHasWord(std::string_view a_name, const std::vector<std::string>& a_words)
	{
		std::vector<std::string> parts(1);
		bool                     lowerBefore = false;
		for (const char c : a_name) {
			const auto u = static_cast<unsigned char>(c);
			if (!std::isalpha(u) || (std::isupper(u) && lowerBefore)) {
				if (!parts.back().empty()) parts.emplace_back();
			}
			if (std::isalpha(u)) parts.back() += static_cast<char>(std::tolower(u));
			lowerBefore = std::islower(u) != 0;
		}
		for (std::string word : a_words) {
			for (char& c : word) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			if (word.empty()) continue;
			const bool ending = word == "fish" || word == "crab";
			for (const auto& part : parts) {
				if (part == word || (ending && part.ends_with(word))) return true;
			}
		}
		return false;
	}

	bool IsNightHour(float a_hour, float a_nightStart, float a_nightEnd)
	{
		const float h = std::fmod(std::fmod(a_hour, 24.0f) + 24.0f, 24.0f);
		return a_nightStart > a_nightEnd ? (h >= a_nightStart || h < a_nightEnd) : (h >= a_nightStart && h < a_nightEnd);
	}

	float ComputeChance(const ChanceInput& a_in)
	{
		float chance = a_in.night ? a_in.chanceNight : a_in.chanceDay;
		// Up to +50% of the base chance on very long roads.
		if (a_in.longerTripsRiskier) chance *= 1.0f + 0.5f * std::clamp(a_in.routeLength / 250000.0f, 0.0f, 1.0f);
		chance += static_cast<float>(std::max(0, a_in.followers)) * a_in.followerBonus;
		chance += a_in.campBonus;
		return std::clamp(chance, 0.0f, 100.0f);
	}

	std::optional<AmbushPoint> PickAmbush(const World& a_world, const Route& a_route, float a_minFraction, float a_maxFraction,
		const std::vector<Zone>& a_safe, std::optional<float> a_preferredAlong, std::mt19937& a_rng)
	{
		const float lo = a_route.length * std::clamp(a_minFraction, 0.0f, 1.0f);
		const float hi = a_route.length * std::clamp(a_maxFraction, a_minFraction, 1.0f);
		auto        allowed = [&](const RoutePoint& p) {
			if (!p.road) return false;
			return std::none_of(a_safe.begin(), a_safe.end(), [&](const Zone& z) { return std::hypot(p.pos.x - z.x, p.pos.y - z.y) < z.radius; });
		};

		std::vector<std::size_t> candidates;
		for (std::size_t i = 0; i < a_route.points.size(); ++i) {
			const auto& p = a_route.points[i];
			// A camp next to the road may sit outside the usual fractions, but never in a town.
			const bool inRange = a_preferredAlong ? true : (p.along >= lo && p.along <= hi);
			if (inRange && allowed(p)) candidates.push_back(i);
		}
		if (candidates.empty()) return std::nullopt;

		if (a_preferredAlong) {
			std::sort(candidates.begin(), candidates.end(), [&](std::size_t a, std::size_t b) {
				return std::fabs(a_route.points[a].along - *a_preferredAlong) < std::fabs(a_route.points[b].along - *a_preferredAlong);
			});
		} else {
			std::shuffle(candidates.begin(), candidates.end(), a_rng);
		}

		// Strict first (fully open surroundings), then tolerate a narrow mountain road.
		for (const int open : { 8, 6 }) {
			const std::size_t attempts = std::min<std::size_t>(candidates.size(), 32);
			for (std::size_t n = 0; n < attempts; ++n) {
				const auto  index = candidates[n];
				const auto& p = a_route.points[index];
				SpotRequest request;
				request.center = p.pos;
				request.maxRadius = 384.0f;
				request.openNeighbours = open;
				request.maxHeightDelta = 400.0f;
				const auto spot = FindSpot(a_world, request);
				if (!spot) continue;
				AmbushPoint out;
				out.index = index;
				out.along = p.along;
				out.landing = *spot;
				out.heading = HeadingAt(a_route, index);
				return out;
			}
		}
		return std::nullopt;
	}

	std::vector<Point> PickSpawnSpots(const World& a_world, const Route& a_route, const AmbushPoint& a_ambush, int a_count, std::mt19937& a_rng)
	{
		std::vector<Point> out;
		std::vector<Point> avoid{ a_ambush.landing };
		for (int i = 0; i < a_count; ++i) {
			const bool  ahead = (i % 2) == 0;
			const float distance = 700.0f + static_cast<float>(i / 2) * 180.0f + Uniform(a_rng, -80.0f, 80.0f);

			std::optional<Point> spot;
			// Along the road first (both directions, the trip's end can be close), then anywhere around.
			for (const float direction : { ahead ? 1.0f : -1.0f, ahead ? -1.0f : 1.0f }) {
				const float along = a_ambush.along + direction * distance;
				if (along < 0.0f || along > a_route.length) continue;
				SpotRequest request;
				request.center = a_route.points[IndexAt(a_route, along)].pos;
				request.maxRadius = 448.0f;
				request.requireRoad = false;
				request.openNeighbours = 5;
				request.maxHeightDelta = 500.0f;
				spot = FindSpot(a_world, request, avoid, 140.0f);
				if (spot) break;
			}
			if (!spot) {
				SpotRequest request;
				request.center = a_ambush.landing;
				request.minRadius = 450.0f;
				request.maxRadius = 2000.0f;
				request.requireRoad = false;
				request.openNeighbours = 4;
				request.maxHeightDelta = 500.0f;
				spot = FindSpot(a_world, request, avoid, 140.0f);
			}
			if (!spot) break;
			out.push_back(*spot);
			avoid.push_back(*spot);
		}
		return out;
	}

	std::vector<std::uint32_t> ComposeGroup(const std::vector<GroupCandidate>& a_candidates, int a_count, std::mt19937& a_rng)
	{
		std::vector<std::uint32_t> out;
		if (a_count <= 0) return out;
		std::vector<const GroupCandidate*> all;
		for (const auto& c : a_candidates) all.push_back(&c);
		const auto* leader = Weighted(all, a_rng);
		if (!leader) return out;
		std::vector<const GroupCandidate*> pack;
		for (const auto& c : a_candidates) {
			if (c.category == leader->category && Allied(*leader, c)) pack.push_back(&c);
		}
		out.push_back(leader->id);
		while (static_cast<int>(out.size()) < a_count) {
			const auto* member = Weighted(pack, a_rng);
			out.push_back(member ? member->id : leader->id);
		}
		return out;
	}
}
