#pragma once

// Where the flat world map's paper is. Markers, road and traveller must all be projected at exactly that
// height, or they swim against the paper as the camera moves. No game types here.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace fta
{
	// The height a flat-marker mod's JSON gives for a worldspace: an object holding "editorID",
	// "markerHeight" and "enabled" (FlatMapMarkers SSE). Nothing if absent or switched off.
	inline std::optional<float> FlatMarkerHeight(std::string_view a_json, std::string_view a_worldEditorID)
	{
		auto lower = [](std::string_view a_text) {
			std::string out(a_text);
			for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
			return out;
		};
		const auto world = lower(a_worldEditorID);
		if (world.empty()) return std::nullopt;
		// The value that follows "key": in one object, without quotes or spaces.
		auto value = [](std::string_view a_object, std::string_view a_key) -> std::string {
			auto at = a_object.find("\"" + std::string(a_key) + "\"");
			if (at == std::string_view::npos) return {};
			at = a_object.find(':', at);
			if (at == std::string_view::npos) return {};
			at = a_object.find_first_not_of(" \t\r\n", at + 1);
			if (at == std::string_view::npos) return {};
			if (a_object[at] == '"') {
				const auto end = a_object.find('"', at + 1);
				return end == std::string_view::npos ? std::string{} : std::string(a_object.substr(at + 1, end - at - 1));
			}
			return std::string(a_object.substr(at, a_object.find_first_of(",} \t\r\n", at) - at));
		};
		// Innermost objects only.
		std::size_t open = std::string_view::npos;
		for (std::size_t i = 0; i < a_json.size(); ++i) {
			if (a_json[i] == '{') {
				open = i;
			} else if (a_json[i] == '}' && open != std::string_view::npos) {
				const auto object = a_json.substr(open, i - open + 1);
				open = std::string_view::npos;
				if (lower(value(object, "editorID")) != world || value(object, "enabled") == "false") continue;
				const auto  text = value(object, "markerHeight");
				char*       end = nullptr;
				const float height = std::strtof(text.c_str(), &end);
				if (!text.empty() && end != text.c_str() && std::isfinite(height)) return height;
			}
		}
		return std::nullopt;
	}

	struct PlaneFit
	{
		float height{ 0 };
		float error{ 1e9f };  // screen units (0..1)
		bool  certain{ false };  // the samples really do tell this height from its neighbours
	};

	// The height between a_low and a_high at which a_error (how far projections at that height are from what
	// the game drew) is smallest.
	template <class Error>
	[[nodiscard]] PlaneFit SolvePlane(const Error& a_error, float a_low, float a_high)
	{
		PlaneFit best;
		float    step = (a_high - a_low) / 160.0f;
		for (int pass = 0; pass < 4; ++pass) {
			const float from = pass ? best.height - step * 8.0f : a_low;
			const float to = pass ? best.height + step * 8.0f : a_high;
			if (pass) step = (to - from) / 40.0f;
			const int count = static_cast<int>(std::lround((to - from) / step));
			for (int i = 0; i <= count; ++i) {
				const float z = from + step * static_cast<float>(i);
				if (const float error = a_error(z); error < best.error) best.height = z, best.error = error;
			}
		}
		// Moving 2000 units either way must make things clearly worse.
		const float beside = std::min(a_error(best.height - 2000.0f), a_error(best.height + 2000.0f));
		best.certain = beside > best.error * 2.0f + 0.001f;
		return best;
	}
}
