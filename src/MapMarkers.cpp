#include "MapMarkers.h"

#include <RE/E/ExtraMapMarker.h>
#include <RE/M/MapMenuMarker.h>

namespace MapMarkers
{
	namespace
	{
		constexpr std::uint32_t kStride = 4;       // show, x, y, rotation in the movie's MarkerData
		constexpr std::uint32_t kYouAreHere = 65;  // the player's own arrow

		struct Sample
		{
			RE::NiPoint3 pos;    // of the reference, in the map's worldspace
			float        x, y;   // where the game drew it, 0..1
		};

		bool Project(RE::NiCamera& a_lens, const RE::NiPoint3& a_point, float& a_x, float& a_y)
		{
			float x = 0.0f, y = 0.0f, z = 0.0f;
			if (!a_lens.WorldPtToScreenPt3(a_point, x, y, z, 1e-5f) || !std::isfinite(x) || !std::isfinite(y) || z < 0.0f) return false;
			a_x = x;
			a_y = 1.0f - y;
			return true;
		}

		// References of a child worldspace (a walled city) are shown at their place on the parent map.
		RE::NiPoint3 OnMap(const RE::TESObjectREFR& a_ref, const RE::TESWorldSpace* a_map)
		{
			auto        pos = a_ref.GetPosition();
			const auto* world = a_ref.GetWorldspace();
			for (int i = 0; world && world != a_map && i < 6; ++i) {
				const auto& offset = world->worldMapOffsetData;
				if (offset.mapScale > 0.0f) {
					pos = pos * offset.mapScale;
					pos.x += offset.mapOffsetX;
					pos.y += offset.mapOffsetY;
				}
				world = world->parentWorld;
			}
			return pos;
		}

		float Median(std::vector<float> a_values)
		{
			if (a_values.empty()) return 1e9f;
			std::ranges::nth_element(a_values, a_values.begin() + a_values.size() / 2);
			return a_values[a_values.size() / 2];
		}

		// Least squares for one screen axis; keeps the identity when the samples cannot support a fit.
		void FitAxis(const std::vector<std::pair<float, float>>& a_pairs, float& a_scale, float& a_shift)
		{
			a_scale = 1.0f;
			a_shift = 0.0f;
			if (a_pairs.size() < 3) return;
			float mx = 0.0f, my = 0.0f;
			for (const auto& [p, s] : a_pairs) mx += p, my += s;
			mx /= static_cast<float>(a_pairs.size());
			my /= static_cast<float>(a_pairs.size());
			float xx = 0.0f, xy = 0.0f;
			for (const auto& [p, s] : a_pairs) xx += (p - mx) * (p - mx), xy += (p - mx) * (s - my);
			if (xx < 0.01f) return;
			const float scale = xy / xx;
			if (std::fabs(scale) < 0.8f || std::fabs(scale) > 1.25f) return;
			a_scale = scale;
			a_shift = my - scale * mx;
		}

		bool ReadArray(RE::MapMenu::RUNTIME_DATA2& a_data, RE::GFxValue& a_array)
		{
			return a_data.mapMovie.IsObject() && a_data.mapMovie.GetMember("MarkerData", &a_array) && a_array.IsArray();
		}

		void ShowContainers(RE::MapMenu::RUNTIME_DATA2& a_data, bool a_icons)
		{
			for (const char* name : { "_markerContainer", "MarkerContainer" }) {
				RE::GFxValue clip;
				if (a_data.mapMovie.GetMember(name, &clip) && clip.IsDisplayObject()) clip.SetMember("_visible", RE::GFxValue(a_icons));
			}
			// The name of the hovered place would stay behind where the cursor was.
			RE::GFxValue description;
			if (a_data.mapMovie.GetMember("_markerDescriptionHolder", &description) && description.IsDisplayObject()) {
				description.SetMember("_visible", RE::GFxValue(false));
			}
		}
	}

	void Sync::Calibrate(RE::MapMenu::RUNTIME_DATA2& a_data, RE::NiCamera& a_lens, float a_sheetHeight)
	{
		anchors.clear();
		const auto  count = a_data.mapMarkers.size();
		const auto* player = RE::PlayerCharacter::GetSingleton();
		RE::GFxValue array;
		const bool   readable = ReadArray(a_data, array) && array.GetArraySize() >= count * kStride;
		std::vector<Sample> samples;
		anchors.resize(count);
		for (std::uint32_t i = 0; i < count; ++i) {
			const auto& marker = a_data.mapMarkers[i];
			auto&       anchor = anchors[i];
			anchor.ref = marker.ref;
			const auto ref = RE::TESObjectREFR::LookupByHandle(marker.ref);
			if (!ref || ref.get() == player || marker.type == kYouAreHere) continue;
			anchor.pos = OnMap(*ref, a_data.worldSpace);
			// A location shows once it is on the player's map; anything else in the list (quests) always.
			const auto* extra = ref->extraList.GetByType<RE::ExtraMapMarker>();
			anchor.show = !extra || !extra->mapData || extra->mapData->flags.all(RE::MapMarkerData::Flag::kVisible);
			if (!readable) continue;

			RE::GFxValue show, x, y;
			array.GetElement(i * kStride, &show);
			array.GetElement(i * kStride + 1, &x);
			array.GetElement(i * kStride + 2, &y);
			const bool shown = (show.IsBool() && show.GetBool()) || (show.IsNumber() && show.GetNumber() != 0.0);
			if (shown && x.IsNumber() && y.IsNumber()) {
				samples.push_back({ anchor.pos, static_cast<float>(x.GetNumber()), static_cast<float>(y.GetNumber()) });
			}
		}

		// The default: our own projection, on the plane the road is drawn on.
		ownHeight = a_sheetHeight <= 0.0f;
		height = a_sheetHeight;
		ax = ay = 1.0f;
		bx = by = 0.0f;

		// What the game has drawn can refine it, but only if it is up to date. It often is not: the game
		// stops updating the icons while the confirmation is open.
		float best = 0.015f;
		for (const auto& model : { std::pair{ ownHeight, height }, std::pair{ true, 0.0f }, std::pair{ false, a_data.playerMarkerPosition.z } }) {
			std::vector<std::pair<float, float>> xs, ys;
			for (const auto& sample : samples) {
				auto point = sample.pos;
				if (!model.first) point.z = model.second;
				float x = 0.0f, y = 0.0f;
				if (!Project(a_lens, point, x, y)) continue;
				xs.emplace_back(x, sample.x);
				ys.emplace_back(y, sample.y);
			}
			if (xs.size() < 5) continue;
			float sx = 1.0f, tx = 0.0f, sy = 1.0f, ty = 0.0f;
			FitAxis(xs, sx, tx);
			FitAxis(ys, sy, ty);
			std::vector<float> errors;
			for (std::size_t i = 0; i < xs.size(); ++i) {
				errors.push_back(std::hypot(sx * xs[i].first + tx - xs[i].second, sy * ys[i].first + ty - ys[i].second));
			}
			if (const float median = Median(errors); median < best) {
				best = median;
				ownHeight = model.first;
				height = model.second;
				ax = sx, bx = tx, ay = sy, by = ty;
				fitted = true;
			}
		}
		logger::info("Map markers: {} of them, {} on screen, movie data {}; {} ({}, x {:.2f}{:+.3f}, y {:.2f}{:+.3f}).", count, samples.size(),
			readable ? "ready" : "not ready yet", fitted ? "matched to the game's drawing" : "placed by the mod's own projection",
			ownHeight ? std::string("own height") : std::format("plane at {:.0f}", height), ax, bx, ay, by);
	}

	void Sync::Update(RE::MapMenu::RUNTIME_DATA2& a_data, RE::NiCamera& a_lens)
	{
		RE::GFxValue array;
		const auto   count = a_data.mapMarkers.size();
		if (!ReadArray(a_data, array) || array.GetArraySize() < count * kStride) {
			if (!missing) {
				missing = true;
				logger::info("Map markers: the movie holds {} values for {} markers; waiting for the rest.",
					array.IsArray() ? array.GetArraySize() : 0, count);
			}
			return;
		}
		if (missing) {
			missing = false;
			logger::info("Map markers: the movie data is there now.");
		}
		for (std::uint32_t i = 0; i < count; ++i) {
			bool  show = false;
			float x = 0.0f, y = 0.0f;
			// The game may rebuild its list (a new quest target): only trust entries that are still the same.
			if (i < anchors.size() && anchors[i].show && anchors[i].ref == a_data.mapMarkers[i].ref) {
				auto point = anchors[i].pos;
				if (!ownHeight) point.z = height;
				if (Project(a_lens, point, x, y)) {
					x = ax * x + bx;
					y = ay * y + by;
					show = x >= 0.0f && x <= 1.0f && y >= 0.0f && y <= 1.0f;
				}
			}
			array.SetElement(i * kStride, RE::GFxValue(show));
			if (show) {
				array.SetElement(i * kStride + 1, RE::GFxValue(static_cast<double>(x)));
				array.SetElement(i * kStride + 2, RE::GFxValue(static_cast<double>(y)));
			}
		}
		a_data.mapMovie.Invoke("RefreshMarkers", nullptr, nullptr, 0);
		ShowContainers(a_data, true);
	}

	void Sync::Hide(RE::MapMenu::RUNTIME_DATA2& a_data)
	{
		RE::GFxValue array;
		if (!ReadArray(a_data, array)) return;
		for (std::uint32_t i = 0; i < array.GetArraySize(); i += kStride) array.SetElement(i, RE::GFxValue(false));
		a_data.mapMovie.Invoke("RefreshMarkers", nullptr, nullptr, 0);
		ShowContainers(a_data, false);
	}
}
