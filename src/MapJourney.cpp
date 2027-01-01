#include "MapJourney.h"

#include "Api.h"
#include "JourneyArt.h"
#include "JourneyUI.h"
#include "MapMarkers.h"
#include "Seamless.h"
#include "Settings.h"

#include "../include/RoadsideEncountersAPI.h"

#include <RE/B/BSResourceNiBinaryStream.h>

#undef GetObject  // a Windows macro with the name of the method used below

namespace MapJourney
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		constexpr const char* kClipName = "roadsideJourney";
		constexpr const char* kClipPath = "_root.roadsideJourney";
		constexpr float       kLeadIn = 1.0f;          // the camera pans to the start
		constexpr float       kHold = 0.8f;            // pause at the end of the road
		constexpr float       kHoldEncounter = 1.6f;   // longer, to show the ambush mark
		constexpr float       kSkipGuard = 0.4f;       // ignores the click that confirmed the travel
		constexpr float       kLoadLimit = 25.0f;      // seconds to wait for the area before giving up
		constexpr float       kFade = 0.5f;            // to black, over the map
		constexpr float       kBlack = 0.4f;           // stays black while the game takes over
		constexpr float       kZoomTime = 1.8f;        // the camera glides to the fixed view
		constexpr float       kDepartAt = 0.6f;        // the player is moved, once the world map has proven to be the one showing
		constexpr float       kZoomLimit = 5.0f;       // the walk starts by then, whatever the camera does
		constexpr float       kPauseAfter = 0.4f;      // the loaded world settles, then waits for the map
		constexpr float       kOpenDelay = 0.35f;      // a map we opened needs a moment before it can be used
		constexpr float       kChoiceGuard = 0.8f;     // a press meant for skipping does not answer the panel
		constexpr float       kChoiceLimit = 60.0f;    // without an answer: fight, or move on from an event
		constexpr float       kMessage = 1.6f;         // the outcome is read before anything else happens
		constexpr float       kMouseStep = 30.0f;      // mouse travel that moves the choice
		constexpr const char* kSkinPath = "Interface/RoadsideEncounters/journey.swf";
		constexpr const char* kThemePath = "Data/SKSE/Plugins/RoadsideEncounters/Theme.ini";

		// The panel at the ambush.
		enum class Stage
		{
			kNone,     // nothing to ask
			kWalking,  // on the way there
			kAsking,
			kAnswering,  // the answer is being worked out
			kAnswered
		};

		// The map camera placed by hand: where it looks and how far back it stands along its own view line.
		// The map's zoom setting is never touched, so it cannot fight back, whatever the player left it at.
		struct Rig
		{
			RE::MapCamera* camera{ nullptr };  // only compared
			RE::NiPoint3   eye{};              // wanted position of the lens
			RE::NiPoint3   from{};             // what was in the middle of the screen at the start
			RE::NiPoint3   position{};         // the game's map position at the start
			float          fromDistance{ 0.0f };
			float          widthPerDistance{ 0.0f };
			float          started{ 0.0f };
			int            hooked{ 0 };    // times the camera's own update ran
			int            moved{ 0 };     // times the camera had to be put back or moved on
			bool           ready{ false };
			bool           failed{ false };
		};

		struct Journey
		{
			RE::MapMenu*                                       menu{ nullptr };  // only compared, never owned
			Proceed                                            proceed;
			MapMarkers::Sync                                   markers;
			bool                                               calibrated{ false };
			Art::Pt                                            heading{ 0.0f, -1.0f };  // on screen, smoothed
			int                                                octant{ 0 };             // the way the figure faces
			bool                                               hasHeading{ false };
			std::optional<float>                               walkFrom;  // seconds after the start; the zoom is fixed from then
			std::optional<Clock::time_point>                   loaded;
			bool                                               held{ false };
			Plan                                               plan;
			std::vector<float>                                 along;     // distance along plan.path, per point
			float                                              surface{ 0.0f };  // height of a flat map sheet, 0 for a 3D map
			Rig                                                rig;
			float                                              firstWidth{ 0.0f };
			float                                              width{ 0.0f };
			bool                                               zoomDone{ false };
			// the end of a journey without a loading screen
			std::optional<Clock::time_point>                   fading;
			std::optional<Clock::time_point>                   closing;
			bool                                               departAsked{ false };
			int                                                framesAway{ 0 };  // since the player was moved, for the log
			Clock::time_point                                  started{};
			Clock::time_point                                  lastFrame{};
			Clock::time_point                                  lastTrace{};
			RE::NiPoint3                                       offset{};  // camera position minus the point it centres
			bool                                               skip{ false };
			bool                                               queued{ false };  // waiting for the confirmation to run

			Theme                                              theme;
			Stage                                              stage{ Stage::kNone };
			Clock::time_point                                  asked{};
			int                                                selected{ -1 };
			bool                                               confirmed{ false };
			float                                              mouse{ 0.0f };
			std::string                                        message;  // the outcome, shown for a moment
			float                                              messageUntil{ 0.0f };
			float                                              answeredAt{ 0.0f };
			bool                                               stopHere{ false };  // the journey ends at the stop it asked at
			float                                              base{ 0.0f };       // distance where the current leg began
			float                                              hoursBase{ 0.0f };
			float                                              hoursEnd{ -1.0f };
			int                                                skin{ 0 };  // 0 not looked for, 1 loading, -1 none
		};
		std::optional<Journey> g_journey;

		// A journey waiting for the map to open (carriages).
		struct Pending
		{
			Plan              plan;
			Proceed           proceed;
			Clock::time_point asked;
			std::optional<Clock::time_point> shown;
			bool                             sent{ false };  // the request to open the map
		};
		std::optional<Pending> g_pending;

		float Seconds(Clock::duration a_duration) { return std::chrono::duration<float>(a_duration).count(); }

		// The pointer has nothing to do on the map while the journey plays.
		void ShowCursor(bool a_show)
		{
			auto* ui = RE::UI::GetSingleton();
			auto  cursor = ui ? ui->GetMenu(RE::CursorMenu::MENU_NAME) : nullptr;
			if (cursor && cursor->uiMovie) cursor->uiMovie->SetVisible(a_show);
		}

		void EndVisuals()
		{
			ShowCursor(true);
			Api::SetJourneyActive(false);
		}

		RE::MapCameraStates::World* WorldState(RE::MapCamera& a_camera)
		{
			const auto* current = a_camera.currentState.get();
			for (auto& state : a_camera.unk68) {
				if (state && state.get() == current) return state.get();
			}
			return nullptr;  // still in a transition
		}

		RE::NiCamera* Lens(RE::MapCamera& a_camera)
		{
			auto* root = a_camera.cameraRoot.get();
			if (!root) return nullptr;
			for (auto& child : root->GetChildren()) {
				if (auto* lens = child ? netimmerse_cast<RE::NiCamera*>(child.get()) : nullptr) return lens;
			}
			return nullptr;
		}

		struct ScreenPoint
		{
			float x{ 0 }, y{ 0 };  // 0..1, from the top left
		};

		std::optional<ScreenPoint> Project(RE::NiCamera& a_lens, const RE::NiPoint3& a_point)
		{
			float x = 0.0f, y = 0.0f, z = 0.0f;
			if (!a_lens.WorldPtToScreenPt3(a_point, x, y, z, 1e-5f) || !std::isfinite(x) || !std::isfinite(y) || z < 0.0f) return std::nullopt;
			return ScreenPoint{ x, 1.0f - y };
		}

		RE::NiPoint3 PointAt(const Journey& a_journey, float a_along, std::size_t& a_index)
		{
			const auto& along = a_journey.along;
			const auto& path = a_journey.plan.path;
			const auto  it = std::upper_bound(along.begin(), along.end(), a_along);
			a_index = it == along.begin() ? 0 : static_cast<std::size_t>(it - along.begin()) - 1;
			if (a_index + 1 >= path.size()) return path.back();
			const float span = along[a_index + 1] - along[a_index];
			const float t = span > 0.0f ? std::clamp((a_along - along[a_index]) / span, 0.0f, 1.0f) : 0.0f;
			return path[a_index] + (path[a_index + 1] - path[a_index]) * t;
		}

		// Moves the map camera until the point sits in the middle of the screen. It only relies on the
		// camera position translating the view: how far each step must go is measured by projecting.
		void Follow(Journey& a_journey, RE::MapCameraStates::World& a_state, RE::NiCamera& a_lens, const RE::NiPoint3& a_point, float a_delta)
		{
			// Once walking the camera has to keep up exactly: close to the ground any lag loses the traveller.
			const float soft = 1.0f - std::exp(-6.0f * a_delta);
			const float tight = a_journey.walkFrom ? std::clamp((Seconds(Clock::now() - a_journey.started) - *a_journey.walkFrom) * 2.0f, 0.0f, 1.0f) : 0.0f;
			const float gain = soft + (1.0f - soft) * tight;
			auto&       position = a_state.currentPosition;
			a_state.currentPositionScrollOffset = {};

			constexpr float kProbe = 500.0f;
			const auto      here = Project(a_lens, a_point);
			const auto      east = Project(a_lens, a_point + RE::NiPoint3{ kProbe, 0.0f, 0.0f });
			const auto      north = Project(a_lens, a_point + RE::NiPoint3{ 0.0f, kProbe, 0.0f });
			float           dx = 0.0f, dy = 0.0f;
			bool            measured = false;
			if (here && east && north) {
				const float a = (east->x - here->x) / kProbe, b = (north->x - here->x) / kProbe;
				const float c = (east->y - here->y) / kProbe, d = (north->y - here->y) / kProbe;
				const float det = a * d - b * c;
				if (std::fabs(det) > 1e-14f) {
					const float ex = here->x - 0.5f, ey = here->y - 0.5f;
					// Moving the camera by m shifts the point by -J m on screen, so m = J^-1 e.
					dx = (d * ex - b * ey) / det;
					dy = (a * ey - c * ex) / det;
					measured = std::isfinite(dx) && std::isfinite(dy);
					if (measured && std::fabs(ex) < 0.05f && std::fabs(ey) < 0.05f) a_journey.offset = position - a_point;
				}
			}
			if (!measured) {
				// Behind the camera: head for where the point was last centred from.
				dx = a_point.x + a_journey.offset.x - position.x;
				dy = a_point.y + a_journey.offset.y - position.y;
			}
			const float length = std::hypot(dx, dy) * gain;
			const float limit = 250000.0f * a_delta;
			const float scale = gain * (length > limit && length > 0.0f ? limit / length : 1.0f);
			position.x += dx * scale;
			position.y += dy * scale;
		}

		// ------------------------------------------------------------------ drawing (on the map's own movie)
		struct Canvas
		{
			RE::GFxValue clip;
			RE::GRectF   frame;

			float X(const ScreenPoint& a_p) const { return frame.left + a_p.x * (frame.right - frame.left); }
			float Y(const ScreenPoint& a_p) const { return frame.top + a_p.y * (frame.bottom - frame.top); }
			float Unit() const { return (frame.bottom - frame.top) / 100.0f; }  // 1% of the screen height

			void Call(const char* a_name, std::initializer_list<double> a_args)
			{
				std::array<RE::GFxValue, 3> args;
				std::size_t                 count = 0;
				for (const double value : a_args) {
					if (count < args.size()) args[count++] = RE::GFxValue(value);
				}
				clip.Invoke(a_name, nullptr, count ? args.data() : nullptr, count);
			}
			// A centred line of text (wrapped if need be) in the theme's font.
			void Text(int a_slot, float a_x, float a_y, float a_width, float a_size, const std::string& a_font, unsigned a_color, const std::string& a_text)
			{
				const auto   name = std::format("rseText{}", a_slot);
				RE::GFxValue field;
				if (!clip.GetMember(name.c_str(), &field) || !field.IsDisplayObject()) {
					std::array<RE::GFxValue, 6> args{ RE::GFxValue(name.c_str()), RE::GFxValue(100.0 + a_slot), RE::GFxValue(0.0), RE::GFxValue(0.0),
						RE::GFxValue(10.0), RE::GFxValue(10.0) };
					clip.Invoke("createTextField", nullptr, args.data(), args.size());
					if (!clip.GetMember(name.c_str(), &field) || !field.IsDisplayObject()) return;
					for (const char* on : { "html", "multiline", "wordWrap", "embedFonts" }) field.SetMember(on, RE::GFxValue(true));
					field.SetMember("selectable", RE::GFxValue(false));
				}
				std::string escaped;
				for (const char ch : a_text) {
					if (ch == '&') escaped += "&amp;";
					else if (ch == '<') escaped += "&lt;";
					else if (ch == '>') escaped += "&gt;";
					else escaped += ch;
				}
				const auto html = std::format("<p align='center'><font face='{}' size='{}' color='#{:06X}'>{}</font></p>", a_font,
					std::max(1, static_cast<int>(a_size + 0.5f)), a_color & 0xFFFFFF, escaped);
				field.SetMember("_x", RE::GFxValue(static_cast<double>(a_x)));
				field.SetMember("_y", RE::GFxValue(static_cast<double>(a_y)));
				field.SetMember("_width", RE::GFxValue(static_cast<double>(a_width)));
				field.SetMember("_height", RE::GFxValue(static_cast<double>(a_size * 3.2f)));
				field.SetTextHTML(html.c_str());
				field.SetMember("_visible", RE::GFxValue(true));
			}
			void HideText()
			{
				for (int i = 0; i < UI::kSlots; ++i) {
					RE::GFxValue field;
					if (clip.GetMember(std::format("rseText{}", i).c_str(), &field) && field.IsDisplayObject()) field.SetMember("_visible", RE::GFxValue(false));
				}
			}
			void Style(float a_width, std::uint32_t a_color, float a_alpha) { Call("lineStyle", { a_width, static_cast<double>(a_color), a_alpha }); }
			void Move(float a_x, float a_y) { Call("moveTo", { a_x, a_y }); }
			void Line(float a_x, float a_y) { Call("lineTo", { a_x, a_y }); }
			void Fill(std::uint32_t a_color, float a_alpha = 100.0f) { Call("beginFill", { static_cast<double>(a_color), a_alpha }); }
			void EndFill() { Call("endFill", {}); }
		};

		std::optional<Canvas> OpenCanvas(RE::GFxMovieView& a_movie)
		{
			Canvas canvas;
			if (!a_movie.GetVariable(&canvas.clip, kClipPath) || !canvas.clip.IsDisplayObject()) {
				RE::GFxValue root;
				if (!a_movie.GetVariable(&root, "_root") || !root.CreateEmptyMovieClip(&canvas.clip, kClipName, 9000)) return std::nullopt;
			}
			canvas.frame = a_movie.GetVisibleFrameRect();
			canvas.Call("clear", {});
			canvas.HideText();
			return canvas;
		}

		// The road still to be walked, from the traveller onwards; what has been walked disappears. Marks are
		// tied to places on the road (counted from its end), so they do not slide while the camera follows.
		void DrawPathAhead(Canvas& a_canvas, RE::NiCamera& a_lens, const Journey& a_journey, float a_head, float a_worldPerUnit)
		{
			const int   style = Settings::Get().mapJourneyPathStyle;
			const float total = a_journey.along.back();
			const float unit = a_canvas.Unit();
			const auto  color = static_cast<std::uint32_t>(Settings::Get().mapJourneyPathColor);
			auto        screen = [&](float a_along) -> std::optional<Art::Pt> {
				std::size_t index = 0;
				const auto  p = Project(a_lens, PointAt(a_journey, a_along, index));
				if (!p || p->x < -0.1f || p->x > 1.1f || p->y < -0.1f || p->y > 1.1f) return std::nullopt;
				return Art::Pt{ a_canvas.X(*p), a_canvas.Y(*p) };
			};
			// Only the stretch that can be on screen; close to the ground the rest is far outside it.
			const float window = a_journey.width > 0.0f ? a_journey.width * 8.0f : total;
			const float end = std::min(total, a_head + window);
			if (style == Art::kSolid || a_worldPerUnit <= 0.0f) {
				std::vector<std::vector<Art::Pt>> runs(1);
				const float                       fine = a_journey.width > 0.0f ? a_journey.width / 60.0f : 256.0f;
				const int                         samples = std::clamp(static_cast<int>((end - a_head) / std::max(fine, 1.0f)), 1, 600);
				for (int i = 0; i <= samples; ++i) {
					if (const auto p = screen(a_head + (end - a_head) * static_cast<float>(i) / static_cast<float>(samples))) runs.back().push_back(*p);
					else if (!runs.back().empty()) runs.emplace_back();
				}
				Art::Stroke(a_canvas, runs, unit, color);
			} else {
				const float spacing = Art::Spacing(style) * unit * a_worldPerUnit;
				const int   last = static_cast<int>((total - a_head - spacing * 0.4f) / spacing);
				const int   first = std::max(1, static_cast<int>((total - end) / spacing));
				std::vector<std::vector<Art::Pt>> dashes;
				for (int i = std::min(last, first + 600); i >= first; --i) {
					const float at = total - spacing * static_cast<float>(i);
					if (style == Art::kDashed) {
						std::vector<Art::Pt> dash;
						for (int k = 0; k <= 3; ++k) {
							if (const auto p = screen(at + spacing * 0.2f * static_cast<float>(k))) dash.push_back(*p);
						}
						if (dash.size() > 1) dashes.push_back(std::move(dash));
					} else if (const auto p = screen(at)) {
						Art::Mark(a_canvas, style, *p, unit, static_cast<float>(i) * 0.7f + Seconds(Clock::now() - a_journey.started) * 4.0f, color);
					}
				}
				if (style == Art::kDashed) Art::Stroke(a_canvas, dashes, unit, color);
			}
			if (const auto end = screen(total)) Art::Destination(a_canvas, *end, unit, color);
		}

		// ------------------------------------------------------------------ zoom and marker icons
		// Game units across the screen around a point, as the camera shows it now.
		std::optional<float> ViewWidth(RE::NiCamera& a_lens, const RE::NiPoint3& a_point, float a_aspect)
		{
			constexpr float kProbe = 500.0f;
			const auto      here = Project(a_lens, a_point);
			const auto east = Project(a_lens, a_point + RE::NiPoint3{ kProbe, 0.0f, 0.0f });
			const auto north = Project(a_lens, a_point + RE::NiPoint3{ 0.0f, kProbe, 0.0f });
			if (!here || !east || !north) return std::nullopt;
			// East and north on screen, in screen widths; the longer one is the least foreshortened.
			const float across = std::max(std::hypot(east->x - here->x, (east->y - here->y) / a_aspect),
				std::hypot(north->x - here->x, (north->y - here->y) / a_aspect));
			return across > 1e-7f ? std::optional<float>(kProbe / across) : std::nullopt;
		}

		// Puts the camera where the rig wants it. Runs after the camera's own update and again before the
		// frame is drawn on, so the game cannot leave it anywhere else.
		void PlaceCamera(RE::MapCamera& a_camera, Rig& a_rig)
		{
			auto* root = a_camera.cameraRoot.get();
			auto* lens = Lens(a_camera);
			if (!root || !lens) return;
			RE::NiUpdateData update{};
			root->Update(update);  // brings the lens up to date with whatever the game last wrote
			const auto off = a_rig.eye - lens->world.translate;
			if (off.SqrLength() < 1.0f) return;
			++a_rig.moved;
			root->local.translate += off;
			root->Update(update);
		}

		// Measures the camera as the map opened it: what it looks at, from how far, and how wide that is.
		bool MeasureRig(Journey& a_journey, RE::MapCamera& a_camera, RE::NiCamera& a_lens, const RE::NiPoint3& a_head, float a_time, float a_aspect)
		{
			auto&              rig = a_journey.rig;
			const auto&        m = a_lens.world.rotate;
			const RE::NiPoint3 forward{ m.entry[0][0], m.entry[1][0], m.entry[2][0] };
			const float        plane = a_journey.surface > 0.0f ? a_journey.surface : a_head.z;
			const float        distance = forward.z < -0.1f ? (plane - a_lens.world.translate.z) / forward.z : 0.0f;
			if (!(distance > 1.0f)) return false;
			const auto from = a_lens.world.translate + forward * distance;
			const auto seen = Project(a_lens, from);
			const auto width = ViewWidth(a_lens, from, a_aspect);
			if (!seen || !width || std::fabs(seen->x - 0.5f) > 0.1f || std::fabs(seen->y - 0.5f) > 0.1f) return false;
			rig.camera = &a_camera;
			rig.from = from;
			rig.fromDistance = distance;
			rig.widthPerDistance = *width / distance;
			rig.started = a_time;
			rig.eye = a_lens.world.translate;
			if (const auto* state = WorldState(a_camera)) rig.position = state->currentPosition;
			rig.ready = true;
			a_journey.firstWidth = *width;
			logger::info("Map journey: the map opened {:.0f} units wide (camera {:.0f} from the map, looking down {:.2f}); gliding to {:.0f}.", *width, distance,
				-forward.z, a_journey.plan.viewWidth);
			return true;
		}

		// Glides to the fixed view, then keeps the traveller exactly in the middle.
		void DriveCamera(Journey& a_journey, RE::MapCamera& a_camera, RE::MapCameraStates::World& a_state, RE::NiCamera& a_lens,
			const RE::NiPoint3& a_head, float a_time, float a_aspect)
		{
			auto& rig = a_journey.rig;
			a_camera.zoomInput = 0.0f;  // the wheel is not the player's during the journey
			a_state.currentPositionScrollOffset = {};
			const auto&        m = a_lens.world.rotate;
			const RE::NiPoint3 forward{ m.entry[0][0], m.entry[1][0], m.entry[2][0] };
			const float        t = a_journey.skip ? 1.0f : std::clamp((a_time - rig.started) / kZoomTime, 0.0f, 1.0f);
			const float        eased = t * t * (3.0f - 2.0f * t);
			const float        wanted = a_journey.plan.viewWidth / rig.widthPerDistance;
			const float        distance = std::exp(std::log(rig.fromDistance) + (std::log(wanted) - std::log(rig.fromDistance)) * eased);
			const auto         focus = rig.from + (a_head - rig.from) * eased;
			rig.eye = focus - forward * distance;

			// The game's own idea of the position follows along, so it loads the right part of the map.
			a_state.currentPosition.x = rig.position.x + (focus.x - rig.from.x);
			a_state.currentPosition.y = rig.position.y + (focus.y - rig.from.y);
			PlaceCamera(a_camera, rig);
			if (const auto width = ViewWidth(a_lens, focus, a_aspect)) a_journey.width = *width;
			if (t >= 1.0f && !a_journey.zoomDone) {
				a_journey.zoomDone = true;
				logger::info("Map journey: now {:.0f} units wide after {:.1f} s.", a_journey.width, a_time);
			}
		}

		// The compass point (0 up the screen, clockwise in eighths) with some give at the borders, so a road
		// running between two does not make the figure flicker.
		int Octant(float a_x, float a_y, int a_current, bool a_keep)
		{
			constexpr float kStep = 6.2831853f / 8.0f;
			const float     angle = std::atan2(a_x, -a_y);
			const float     off = std::remainder(angle - static_cast<float>(a_current) * kStep, 6.2831853f);
			if (a_keep && std::fabs(off) <= kStep * 0.5f + 0.12f) return a_current;
			return (static_cast<int>(std::lround(angle / kStep)) % 8 + 8) % 8;
		}

		// Calls the game's own Game.FadeOutGame(false, true, ...): from black back to the world.
		void FadeInFromBlack()
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> result;
			vm->DispatchStaticCall("Game", "FadeOutGame", RE::MakeFunctionArguments(false, true, kBlack + 0.3f, 0.8f), result);
		}

		// The local map replaces the world map inside the same menu. It is drawn from the world around the
		// player, frozen in place: moving the player under it can hang the game.
		bool LocalMapShowing(RE::MapMenu* a_map)
		{
			auto* runtime = a_map ? a_map->GetRuntimeData() : nullptr;
			return (runtime && runtime->localMapMenu.GetRuntimeData().showingMap) || (a_map && a_map->menuFlags.all(RE::UI_MENU_FLAGS::kFreezeFrameBackground));
		}

		// ------------------------------------------------------------------ the map's weather
		// The map lights itself with a weather of its own and hands the sky back when it closes. With the world
		// running under it that can go wrong, and the bright map weather stays: take it off again.
		std::optional<Clock::time_point> g_checkSky;

		void ClearMapWeather()
		{
			auto* sky = RE::Sky::GetSingleton();
			auto* defaults = RE::BGSDefaultObjectManager::GetSingleton();
			auto* map = defaults ? defaults->GetObject<RE::TESWeather>(RE::DEFAULT_OBJECT::kWorldMapWeather) : nullptr;
			if (!sky || !map) return;
			auto name = [](const RE::TESWeather* a_weather) { return a_weather ? a_weather->GetFormID() : 0; };
			const bool stuck = sky->currentWeather == map || sky->overrideWeather == map || sky->lastWeather == map || sky->defaultWeather == map;
			logger::info("Sky after the journey: weather {:08X}, override {:08X}, last {:08X}{}", name(sky->currentWeather), name(sky->overrideWeather),
				name(sky->lastWeather), stuck ? "; the map weather was left on, resetting." : ".");
			if (!stuck) return;
			if (sky->overrideWeather == map) sky->ReleaseWeatherOverride();
			if (sky->lastWeather == map) sky->lastWeather = nullptr;
			if (sky->defaultWeather == map) sky->defaultWeather = nullptr;
			sky->ResetWeather();
		}

		// ------------------------------------------------------------------ per frame
		// Behind the black screen: hand the player back to the game and run the arrival (enemies included).
		RE::GPtr<RE::MapMenu> OpenMap()
		{
			auto* ui = RE::UI::GetSingleton();
			return ui ? ui->GetMenu<RE::MapMenu>() : nullptr;
		}

		void ArriveBehindMap()
		{
			if (!g_journey) return;
			const bool loaded = Seamless::Ready();
			logger::info("Map journey: area {} after {:.1f} s; view width {:.0f} -> {:.0f} (camera updates seen {}, placements {}).",
				loaded ? "loaded" : "NOT loaded", Seamless::SecondsSinceDeparture(), g_journey->firstWidth, g_journey->width, g_journey->rig.hooked,
				g_journey->rig.moved);
			Seamless::Release(OpenMap().get());  // the game has to run for the arrival
			Seamless::Finish();
			// The loading screen would have freed the areas left behind; without it, do that here.
			if (auto* tes = RE::TES::GetSingleton(); tes && loaded) tes->PurgeBufferedCells();
			FadeInFromBlack();
			if (g_journey->plan.arrived) g_journey->plan.arrived(loaded);
			g_journey->closing = Clock::now() + std::chrono::milliseconds(static_cast<int>(kBlack * 1000.0f));
		}

		void CloseMap()
		{
			Seamless::Closing(OpenMap().get());
			g_checkSky = Clock::now() + std::chrono::milliseconds(1500);
			g_journey.reset();
			EndVisuals();
			if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
				queue->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
			}
		}

		void DrawBlack(RE::GFxMovieView& a_movie, float a_alpha)
		{
			auto canvas = OpenCanvas(a_movie);
			if (!canvas) return;
			// A skin's clip draws above this one's graphics: it has to go before the screen darkens.
			if (RE::GFxValue skin; canvas->clip.GetMember("skin", &skin) && skin.IsDisplayObject()) skin.SetMember("_visible", RE::GFxValue(false));
			const auto& f = canvas->frame;
			canvas->Call("lineStyle", {});
			canvas->Fill(0x000000, 100.0f * a_alpha);
			canvas->Move(f.left - 20.0f, f.top - 20.0f);
			canvas->Line(f.right + 20.0f, f.top - 20.0f);
			canvas->Line(f.right + 20.0f, f.bottom + 20.0f);
			canvas->Line(f.left - 20.0f, f.bottom + 20.0f);
			canvas->Line(f.left - 20.0f, f.top - 20.0f);
			canvas->EndFill();
		}

		void RunConfirmation()
		{
			SKSE::GetTaskInterface()->AddTask([] {
				if (!g_journey) return;
				const auto proceed = std::move(g_journey->proceed);
				g_journey.reset();
				EndVisuals();
				g_checkSky = Clock::now() + std::chrono::milliseconds(1500);
				if (proceed) proceed();
			});
		}

		// ------------------------------------------------------------------ the panels
		UI::Screen ScreenOf(const Canvas& a_canvas)
		{
			const auto& f = a_canvas.frame;
			return { f.left, f.top, f.right - f.left, f.bottom - f.top };
		}

		// A UI mod's own movie for the panels, loaded into the journey's clip. It is used once it has set
		// rseReady; until then (or without it) the built-in panels are drawn.
		bool Skin(Journey& a_journey, Canvas& a_canvas, RE::GFxValue& a_skin)
		{
			if (a_journey.skin == 0) {
				a_journey.skin = -1;
				if (RE::BSResourceNiBinaryStream(kSkinPath).good() && a_canvas.clip.CreateEmptyMovieClip(&a_skin, "skin", 50)) {
					const RE::GFxValue path("RoadsideEncounters/journey.swf");
					a_skin.Invoke("loadMovie", nullptr, &path, 1);
					a_journey.skin = 1;
					logger::info("Map journey: loading the interface file {}.", kSkinPath);
				}
			}
			RE::GFxValue ready;
			return a_journey.skin == 1 && a_canvas.clip.GetMember("skin", &a_skin) && a_skin.IsDisplayObject() &&
			       a_skin.GetMember("rseReady", &ready) && ready.IsBool() && ready.GetBool();
		}

		void DrawUI(Journey& a_journey, Canvas& a_canvas, float a_distance, float a_time)
		{
			const auto&      settings = Settings::Get();
			const auto&      theme = a_journey.theme;
			const auto       screen = ScreenOf(a_canvas);
			const auto       hidden = Api::HiddenUi();
			const auto&      plan = a_journey.plan;

			// the time on the way
			bool  clock = settings.uiClock && a_journey.hoursEnd >= 0.0f && !(hidden & RoadsideEncounters::kUiClock);
			float hour = plan.startHour, elapsed = 0.0f;
			bool  night = false;
			if (clock) {
				const float span = a_journey.along[plan.stop] - a_journey.base;
				const float share = span > 1.0f ? std::clamp((a_distance - a_journey.base) / span, 0.0f, 1.0f) : 1.0f;
				elapsed = a_journey.hoursBase + (a_journey.hoursEnd - a_journey.hoursBase) * share;
				hour = std::fmod(plan.startHour + elapsed, 24.0f);
				night = settings.nightStartHour > settings.nightEndHour ? (hour >= settings.nightStartHour || hour < settings.nightEndHour) :
				                                                          (hour >= settings.nightStartHour && hour < settings.nightEndHour);
			}

			// the panel
			UI::Panel panel;
			bool      show = false;
			if (a_journey.stage == Stage::kAsking || a_journey.stage == Stage::kAnswering) {
				show = true;
				panel.buttons = true;
				panel.title = !plan.title.empty() ? plan.title : theme.ambushTitle;
				panel.body = !plan.body.empty() ? plan.body : (plan.event ? std::string() : theme.ambushText);
				panel.first = plan.event ? (plan.stopLabel.empty() ? theme.stopLabel : plan.stopLabel) : theme.runLabel;
				panel.second = plan.event ? (plan.continueLabel.empty() ? theme.continueLabel : plan.continueLabel) : theme.fightLabel;
				panel.hint = theme.hint;
				panel.selected = a_journey.selected;
			} else if (!a_journey.message.empty() && a_time < a_journey.messageUntil) {
				show = true;
				panel.title = a_journey.message;
			}
			if (hidden & RoadsideEncounters::kUiPanel) show = false;

			if (panel.buttons && !plan.canRun && !plan.event) panel.first = "-";  // no running from this one

			RE::GFxValue skin;
			if (Skin(a_journey, a_canvas, skin)) {
				auto number = [](float a_value) { return RE::GFxValue(static_cast<double>(a_value)); };
				// A GFxValue only points at the text, so every string passed must outlive the calls below.
				auto word = [](const std::string& a_value) { return RE::GFxValue(a_value.c_str()); };
				const std::string none;
				std::array<RE::GFxValue, 7> ambush{ RE::GFxValue(show), word(panel.title), word(panel.body), word(panel.buttons ? panel.first : none),
					word(panel.buttons ? panel.second : none), RE::GFxValue(static_cast<double>(panel.selected)), word(panel.hint) };
				std::array<RE::GFxValue, 4> time{ RE::GFxValue(clock), number(hour), number(elapsed), RE::GFxValue(night) };
				return;
			}
			if (clock) UI::DrawClock(a_canvas, screen, theme, hour, elapsed, night);
			if (show) {
				UI::DrawPanel(a_canvas, screen, theme, panel);
			}
		}

		// Applies what came back from the choice: fight here, or walk on to the destination.
		void Answered(Answer a_answer)
		{
			if (!g_journey || g_journey->stage != Stage::kAnswering) return;
			auto&       journey = *g_journey;
			auto&       plan = journey.plan;
			const float time = Seconds(Clock::now() - journey.started);
			const bool  tried = journey.selected == (plan.event ? 1 : 0);
			journey.stage = Stage::kAnswered;
			journey.answeredAt = time;
			journey.skip = false;
			if (!a_answer.away) {
				journey.stopHere = true;
				if (!plan.event) {
					journey.message = tried ? journey.theme.caughtText : journey.theme.fightText;
					journey.messageUntil = time + kMessage;
				}
				return;
			}
			// On to the destination: a new leg from here.
			plan.encounter = false;
			if (plan.seamless && !a_answer.seamless) plan.seamless = false;
			if (plan.seamless) plan.landing = a_answer.landing;
			journey.base = journey.along[plan.stop];
			const float remaining = journey.along.back() - journey.base;
			const float share = journey.along.back() > 1.0f ? remaining / journey.along.back() : 0.0f;
			plan.stop = plan.path.size() - 1;
			plan.seconds = std::clamp(plan.seconds * share * 1.5f, 3.0f, std::max(3.0f, plan.seconds));
			journey.hoursBase = std::max(0.0f, plan.hours);
			journey.hoursEnd = plan.fullHours;
			if (!plan.event) {
				journey.message = journey.theme.escapedText;
				journey.messageUntil = time + kMessage;
			}
			journey.walkFrom = time + (plan.event ? 0.2f : 1.0f);
		}

		// The stop with a question: wait, take the answer, and hand it to the planner.
		void Ask(Journey& a_journey, Clock::time_point a_now)
		{
			if (a_journey.stage != Stage::kAsking) return;
			const float waited = Seconds(a_now - a_journey.asked);
			if (waited >= kChoiceLimit) {
				a_journey.selected = 1;  // stand and fight, or carry on past an event
				a_journey.confirmed = true;
			}
			if (!a_journey.confirmed || a_journey.selected < 0) {
				a_journey.confirmed = false;
				return;
			}
			a_journey.stage = Stage::kAnswering;
			SKSE::GetTaskInterface()->AddTask([] {
				if (!g_journey || g_journey->stage != Stage::kAnswering) return;
				// The first button runs away (or stops at an event); the second stands (or continues).
				const bool moveOn = g_journey->selected == (g_journey->plan.event ? 1 : 0) && (g_journey->plan.event || g_journey->plan.canRun);
				Answered(g_journey->plan.answer ? g_journey->plan.answer(moveOn) : Answer{});
			});
		}

		// Takes the map that is showing and starts walking on it.
		bool Start(RE::MapMenu* a_map, Plan a_plan, Proceed a_proceed);

		// A map that was opened for a journey: wait until its camera has arrived.
		void StartPending(RE::MapMenu* a_map)
		{
			const auto now = Clock::now();
			if (!g_pending->shown) g_pending->shown = now;
			auto* data = a_map->GetRuntimeData2();
			if (Seconds(now - *g_pending->shown) < kOpenDelay) return;
			const bool ready = data && a_map->uiMovie && WorldState(data->camera) && Lens(data->camera);
			if (!ready && Seconds(now - *g_pending->shown) < 3.0f) return;
			auto pending = std::move(*g_pending);
			g_pending.reset();
			if (ready && Start(a_map, std::move(pending.plan), pending.proceed)) return;
			EndVisuals();
			SKSE::GetTaskInterface()->AddTask([proceed = std::move(pending.proceed)] {
				if (proceed) proceed();
			});
		}

		void Advance(RE::MapMenu* a_map)
		{
			if (!g_journey && g_pending && g_pending->sent) StartPending(a_map);
			// A map the player is simply using tells where its paper is.
			if (!g_journey && !g_pending && Settings::Get().mapJourney && a_map && a_map->uiMovie && !LocalMapShowing(a_map)) {
				if (auto* data = a_map->GetRuntimeData2()) {
					if (auto* lens = Lens(data->camera)) MapMarkers::Observe(*data, *lens);
				}
			}
			if (!g_journey || g_journey->queued) return;
			auto& journey = *g_journey;
			if (a_map != journey.menu) return;

			const auto  now = Clock::now();
			const float delta = std::clamp(Seconds(now - journey.lastFrame), 0.0f, 0.1f);
			journey.lastFrame = now;
			ShowCursor(false);
			const float time = Seconds(now - journey.started);
			const float hold = journey.plan.encounter ? kHoldEncounter : kHold;
			const bool  asking = journey.stage != Stage::kNone && journey.stage != Stage::kAnswered;
			// Skipping the walk to an ambush leads to the question, not past it.
			if (asking && journey.skip) {
				journey.skip = false;
				if (journey.stage == Stage::kWalking) journey.walkFrom = time - journey.plan.seconds;
			}

			auto* data = a_map->GetRuntimeData2();
			auto* movie = a_map->uiMovie.get();
			auto* state = data ? WorldState(data->camera) : nullptr;
			auto* lens = data ? Lens(data->camera) : nullptr;
			// The zoom comes first and is then left alone: the walk starts when it is done.
			// Without a loading screen it also waits for the area: loading hitches would stutter the walk.
			const bool settled = !journey.plan.seamless || journey.held || journey.stage != Stage::kNone;
			if (!journey.walkFrom && ((time >= kLeadIn && (journey.zoomDone || journey.rig.failed || time >= kZoomLimit) && settled) || journey.skip)) {
				logger::info("Map journey: the walk starts after {:.1f} s.", time);
				journey.walkFrom = time;
			}
			const bool arrived = journey.stopHere ? time >= journey.answeredAt + (journey.plan.event ? 0.3f : kMessage) :
			                                        journey.walkFrom && time >= *journey.walkFrom + journey.plan.seconds + hold;
			const bool over = !movie || (!asking && (journey.skip || arrived));
			if (data && lens && !journey.calibrated) {
				journey.calibrated = true;
				journey.markers.Calibrate(*data, *lens, journey.surface, { journey.plan.movedRef, journey.plan.movedPos, journey.plan.movedWorld });  // before the camera moves
			}

			if (journey.closing) {
				if (data) MapMarkers::Sync::Hide(*data);
				if (movie) DrawBlack(*movie, 1.0f);
				if (data && journey.rig.ready) PlaceCamera(data->camera, journey.rig);
				if (now >= *journey.closing) CloseMap();
				return;
			}
			if (journey.fading) {
				const float alpha = std::min(1.0f, Seconds(now - *journey.fading) / kFade);
				if (data) MapMarkers::Sync::Hide(*data);
				if (movie) DrawBlack(*movie, alpha);
				SKSE::GetTaskInterface()->AddTask([] {
					if (g_journey) Seamless::Tick();
				});
				if (alpha >= 1.0f) {
					journey.queued = true;  // until the arrival has run
					SKSE::GetTaskInterface()->AddTask([] {
						ArriveBehindMap();
						if (g_journey) g_journey->queued = false;
					});
				}
				return;
			}

			if (LocalMapShowing(a_map)) {
				if (!journey.departAsked && !Seamless::Departed()) {
					logger::warn("Map journey: the local map opened; travelling the ordinary way (menu flags {:#x}).", a_map->menuFlags.underlying());
					journey.queued = true;
					RunConfirmation();
					return;
				}
				if (Seamless::Departed() && !journey.fading) {
					logger::warn("Map journey: the local map opened after the player was moved; ending the journey (menu flags {:#x}).", a_map->menuFlags.underlying());
					a_map->menuFlags.reset(RE::UI_MENU_FLAGS::kFreezeFrameBackground);
					journey.fading = now;
					return;
				}
			}
			if (Seamless::Departed() && journey.framesAway < 10) logger::info("Map journey: frame {} after the move.", ++journey.framesAway);

			if (journey.plan.seamless) {
				// Moving the player is game work, not UI work: run it as a task.
				if (!journey.departAsked && !asking && (time >= kDepartAt || over)) {
					journey.departAsked = true;
					SKSE::GetTaskInterface()->AddTask([] {
						if (!g_journey) return;
						auto* ui = RE::UI::GetSingleton();
						auto  map = ui ? ui->GetMenu<RE::MapMenu>() : nullptr;
						// A carriage passenger gets off the seat first, out of sight behind the map.
					if (map && !Seamless::StandUp(map.get())) {
						g_journey->departAsked = false;
						return;
					}
					if (map) Seamless::Depart(map.get(), g_journey->plan.landing);
						if (!Seamless::Departed()) g_journey->plan.seamless = false;
					});
				} else if (Seamless::Departed()) {
					SKSE::GetTaskInterface()->AddTask([] {
						if (g_journey) Seamless::Tick();
					});
					const bool ready = Seamless::Ready();
					if (ready && !journey.loaded) journey.loaded = now;
					if (journey.loaded && !journey.held && !over && Seconds(now - *journey.loaded) >= kPauseAfter) {
						journey.held = true;
						SKSE::GetTaskInterface()->AddTask([] {
							if (g_journey && !g_journey->fading) Seamless::Hold(OpenMap().get());
						});
					}
					if ((over && ready) || (!ready && !journey.held && Seamless::SecondsSinceDeparture() >= kLoadLimit)) journey.fading = now;
				}
			} else if (over) {
				journey.queued = true;
				RunConfirmation();
				return;
			}
			if (!state || !lens || !movie) return;

			// Once over (skipped, or the area still loading) the traveller rests at its stop.
			const float walked = journey.walkFrom ? time - *journey.walkFrom : 0.0f;
			const float t = journey.skip || journey.stopHere ? 1.0f : std::clamp(walked / journey.plan.seconds, 0.0f, 1.0f);
			const float eased = 0.5f * t + 0.5f * t * t * (3.0f - 2.0f * t);
			const float distance = journey.base + (journey.along[journey.plan.stop] - journey.base) * eased;
			if (journey.stage == Stage::kWalking && journey.walkFrom && t >= 1.0f) {
				journey.stage = Stage::kAsking;
				journey.asked = now;
				journey.selected = -1;
				journey.confirmed = false;
			}
			Ask(journey, now);
			std::size_t index = 0, ignored = 0;
			const auto  head = PointAt(journey, distance, index);
			const auto  ahead = PointAt(journey, std::min(journey.along.back(), distance + 4500.0f), ignored);

			const auto  frame = movie->GetVisibleFrameRect();
			const float height = frame.bottom - frame.top;
			const float aspect = height > 1.0f ? (frame.right - frame.left) / height : 16.0f / 9.0f;
			if (!journey.plan.zoom) journey.rig.failed = true;  // switched off: only pan
			if (!journey.rig.ready && !journey.rig.failed && !MeasureRig(journey, data->camera, *lens, head, time, aspect)) {
				journey.rig.failed = true;
				logger::warn("Map journey: the camera could not be measured; it only pans.");
			}
			if (journey.rig.ready) {
				DriveCamera(journey, data->camera, *state, *lens, head, time, aspect);
			} else {
				data->camera.zoomInput = 0.0f;
				Follow(journey, *state, *lens, head, delta);
				if (const auto width = ViewWidth(*lens, head, aspect)) journey.width = *width;
			}
			if (Settings::Get().mapJourneyHideMarkers) {
				MapMarkers::Sync::Hide(*data);
			} else {
				journey.markers.Update(*data, *lens);
			}

			auto canvas = OpenCanvas(*movie);
			if (!canvas) return;
			const float worldPerUnit = journey.width > 0.0f ? journey.width / (frame.right - frame.left) : 0.0f;
			const auto at = Project(*lens, head);
			if (at && Settings::Get().uiSpotlight && !(Api::HiddenUi() & RoadsideEncounters::kUiSpotlight)) {
				UI::Spotlight(*canvas, ScreenOf(*canvas), journey.theme, canvas->X(*at), canvas->Y(*at));
			}
			DrawPathAhead(*canvas, *lens, journey, distance, worldPerUnit);
			if (at) {
				const Art::Pt here{ canvas->X(*at), canvas->Y(*at) };
				if (journey.plan.encounter && t >= 1.0f && !journey.plan.event) {
					Art::Ambush(*canvas, here, canvas->Unit(), time);
				} else {
					// The direction is eased towards the road ahead, so bends are turned rather than jumped.
					if (const auto next = Project(*lens, ahead)) {
						const float dx = canvas->X(*next) - here.x, dy = canvas->Y(*next) - here.y;
						if (const float length = std::hypot(dx, dy); length > 0.5f) {
							const float blend = journey.hasHeading ? 1.0f - std::exp(-3.0f * delta) : 1.0f;
							journey.heading.x += (dx / length - journey.heading.x) * blend;
							journey.heading.y += (dy / length - journey.heading.y) * blend;
							journey.octant = Octant(journey.heading.x, journey.heading.y, journey.octant, journey.hasHeading);
							journey.hasHeading = true;
						}
					}
					// Only the carriage walks, and only while it is on its way.
					const float stride = journey.plan.carriage && journey.walkFrom && t < 1.0f ? walked * 9.0f : -1.0f;
					const int   icon = journey.plan.carriage ? Art::kCarriage : Settings::Get().mapJourneyIcon;
					if (Settings::Get().mapJourneyFlat && icon != Art::kArrow) {
						Art::FlatTraveller(*canvas, icon, here, journey.heading.x, journey.heading.y, canvas->Unit(), stride);
					} else {
						Art::Traveller(*canvas, icon, here, journey.heading.x, journey.heading.y, journey.octant, canvas->Unit(), stride);
					}
				}
			}
			DrawUI(journey, *canvas, distance, time);
			if (Settings::Get().debugLog && now - journey.lastTrace >= std::chrono::seconds(1)) {
				journey.lastTrace = now;
				logger::info("Map journey {:.0f}%: marker ({:.0f}, {:.0f}) on screen ({:.2f}, {:.2f}), camera ({:.0f}, {:.0f}, {:.0f})", 100.0f * t, head.x, head.y,
					at ? at->x : -1.0f, at ? at->y : -1.0f, state->currentPosition.x, state->currentPosition.y, state->currentPosition.z);
			}
		}

		bool Start(RE::MapMenu* a_map, Plan a_plan, Proceed a_proceed)
		{
			if (!a_map || !a_proceed || a_plan.path.size() < 2 || !a_map->uiMovie) return false;
			auto* data = a_map->GetRuntimeData2();
			// The offsets of the map's data differ between game versions; do not touch anything unexpected.
			const auto* world = RE::TESForm::LookupByID<RE::TESWorldSpace>(a_plan.world);
			if (!data || !world || data->worldSpace != world) {
				logger::info("Map journey: the map is not showing the route's worldspace; travelling as usual.");
				return false;
			}
			if (!data->camera.unk68[0] || !Lens(data->camera)) {
				logger::warn("Map journey: the map camera was not found; travelling as usual.");
				return false;
			}

			Journey journey;
			journey.menu = a_map;
			journey.proceed = std::move(a_proceed);
			journey.plan = std::move(a_plan);
			journey.plan.stop = std::min(journey.plan.stop, journey.plan.path.size() - 1);

			// Flat paper maps (FWMF and the like) lie on a sheet high above the world.
			const auto* sheetWorld = world;
			for (int i = 0; i < 8 && sheetWorld->parentWorld && sheetWorld->worldMapOffsetData.mapOffsetZ <= 1000.0f; ++i) sheetWorld = sheetWorld->parentWorld;
			journey.surface = MapMarkers::SheetHeight(sheetWorld);

			// The route is made of 256-unit blocks; average neighbours so the walk does not zigzag.
			auto&      path = journey.plan.path;
			const auto raw = path;
			for (int pass = 0; pass < 2; ++pass) {
				const auto from = pass ? path : raw;
				for (std::size_t i = 1; i + 1 < from.size(); ++i) {
					const std::size_t reach = std::min<std::size_t>({ 4, i, from.size() - 1 - i });
					RE::NiPoint3      sum{};
					for (std::size_t j = i - reach; j <= i + reach; ++j) sum += from[j];
					path[i] = sum / static_cast<float>(2 * reach + 1);
				}
			}
			if (journey.surface > 0.0f) {
				for (auto& point : path) point.z = journey.surface;
			}
			journey.along.push_back(0.0f);
			for (std::size_t i = 1; i < path.size(); ++i) {
				journey.along.push_back(journey.along.back() + path[i].GetDistance(path[i - 1]));
			}
			journey.started = journey.lastFrame = Clock::now();
			if (std::ifstream file(kThemePath, std::ios::binary); file) {
				const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
				journey.theme = Theme::Parse(text);
			}
			journey.stage = journey.plan.choice && journey.plan.answer ? Stage::kWalking : Stage::kNone;
			journey.hoursEnd = journey.plan.hours;
			logger::info("Map journey: {:.0f} units in {:.1f} s{}.", journey.along[journey.plan.stop], journey.plan.seconds,
				journey.plan.seamless ? ", without a loading screen" : "");
			const auto* menu = a_map->GetRuntimeData();
			logger::info("Map journey: zoom {}, local map {}, menu flags {:#x}.", journey.plan.zoom ? "on" : "off",
				menu && menu->localMapMenu.GetRuntimeData().showingMap ? "showing" : "hidden", a_map->menuFlags.underlying());
			g_journey = std::move(journey);
			Api::SetJourneyActive(true);
			g_checkSky.reset();
			Api::Send(Api::kJourneyStarted, "", g_journey->plan.seconds);
			return true;
		}

		struct AdvanceHook
		{
			static void thunk(RE::MapMenu* a_this, float a_interval, std::uint32_t a_time)
			{
				func(a_this, a_interval, a_time);
				try {
					Advance(a_this);
				} catch (const std::exception& e) {
					logger::error("Map journey: {}", e.what());
					if (g_journey) g_journey->skip = true;
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		struct CameraHook
		{
			static void thunk(RE::TESCamera* a_this)
			{
				func(a_this);
				if (g_journey && g_journey->rig.ready && g_journey->rig.camera == a_this) {
					++g_journey->rig.hooked;
					PlaceCamera(*g_journey->rig.camera, g_journey->rig);
				}
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// While the marker walks, the map takes no input; a confirm or cancel press skips to the end.
		bool IsSkipPress(const RE::InputEvent* a_event)
		{
			const auto* button = a_event ? a_event->AsButtonEvent() : nullptr;
			if (!button || !button->IsDown()) return false;
			const auto code = button->GetIDCode();
			switch (button->GetDevice()) {
			case RE::INPUT_DEVICE::kKeyboard:
				return code == 0x01 || code == 0x0F || code == 0x12 || code == 0x1C || code == 0x39;  // Esc, Tab, E, Enter, Space
			case RE::INPUT_DEVICE::kMouse:
				return code == 0 || code == 1;  // left, right
			case RE::INPUT_DEVICE::kGamepad:
				return code == 0x1000 || code == 0x2000;  // A, B
			default:
				return false;
			}
		}

		// Keys on the panel: left and right choose, a confirm press takes it.
		void Choose(Journey& a_journey, const RE::InputEvent* a_event)
		{
			if (const auto* move = a_event->AsMouseMoveEvent()) {
				a_journey.mouse += static_cast<float>(move->mouseInputX);
				if (std::fabs(a_journey.mouse) >= kMouseStep) {
					a_journey.selected = a_journey.mouse < 0.0f ? 0 : 1;
					a_journey.mouse = 0.0f;
				}
				return;
			}
			const auto* button = a_event->AsButtonEvent();
			if (!button || !button->IsDown()) return;
			const auto code = button->GetIDCode();
			switch (button->GetDevice()) {
			case RE::INPUT_DEVICE::kKeyboard:
				if (code == 0x1E || code == 0xCB) a_journey.selected = 0;       // A, left
				else if (code == 0x20 || code == 0xCD) a_journey.selected = 1;  // D, right
				else if (code == 0x12 || code == 0x1C) a_journey.confirmed = true;  // E, Enter
				break;
			case RE::INPUT_DEVICE::kMouse:
				if (code == 0) a_journey.confirmed = true;
				break;
			case RE::INPUT_DEVICE::kGamepad:
				if (code == 0x0004) a_journey.selected = 0;  // d-pad left
				else if (code == 0x0008) a_journey.selected = 1;
				else if (code == 0x1000) a_journey.confirmed = true;  // A
				break;
			default:
				break;
			}
		}

		struct InputHook
		{
			static RE::BSEventNotifyControl thunk(RE::MenuControls* a_this, RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>* a_source)
			{
				// If the map has stopped updating (closed, or covered by another menu), never keep input locked.
				if (!g_journey || Seconds(Clock::now() - g_journey->lastFrame) > 1.0f) return func(a_this, a_event, a_source);
				auto& journey = *g_journey;
				if (journey.stage == Stage::kAsking) {
					if (Seconds(Clock::now() - journey.asked) >= kChoiceGuard) {
						for (auto* event = a_event ? *a_event : nullptr; event; event = event->next) Choose(journey, event);
					}
				} else if (journey.stage != Stage::kAnswering && Seconds(Clock::now() - journey.started) >= kSkipGuard) {
					for (auto* event = a_event ? *a_event : nullptr; event; event = event->next) {
						if (IsSkipPress(event)) journey.skip = true;
					}
				}
				return RE::BSEventNotifyControl::kContinue;
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
	}

	void Install()
	{
		static bool done = false;
		if (done) return;
		done = true;
		REL::Relocation<std::uintptr_t> map{ RE::VTABLE_MapMenu[0] };
		AdvanceHook::func = map.write_vfunc(0x5, AdvanceHook::thunk);
		REL::Relocation<std::uintptr_t> camera{ RE::VTABLE_MapCamera[0] };
		CameraHook::func = camera.write_vfunc(0x2, CameraHook::thunk);
		REL::Relocation<std::uintptr_t> controls{ RE::VTABLE_MenuControls[0] };
		InputHook::func = controls.write_vfunc(0x1, InputHook::thunk);
		logger::info("Hooked the map for the travel animation.");
	}

	namespace
	{
		void RequestMap()
		{
			auto* queue = RE::UIMessageQueue::GetSingleton();
			if (!queue) return;
			// Carriage scripts often fade to black first; the map has to be seen.
			if (auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton()) {
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> result;
				vm->DispatchStaticCall("Game", "FadeOutGame", RE::MakeFunctionArguments(false, true, 0.0f, 0.3f), result);
			}
			g_pending->sent = true;
			g_pending->asked = Clock::now();
			queue->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
		}
	}

	void Open(Plan a_plan, Proceed a_proceed)
	{
		if (g_journey || g_pending) return;
		g_pending = Pending{ std::move(a_plan), std::move(a_proceed), Clock::now(), std::nullopt };
		// A map that is already open (map travel) is closed first: in it the game leaves icons undrawn.
		if (OpenMap()) {
			if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
		} else {
			RequestMap();
		}
	}

	void Poll()
	{
		if (g_checkSky && Clock::now() >= *g_checkSky) {
			auto* ui = RE::UI::GetSingleton();
			if (!g_journey && !g_pending && ui && !ui->IsMenuOpen(RE::MapMenu::MENU_NAME)) {
				g_checkSky.reset();
				ClearMapWeather();
			}
		}
		if (!g_pending || g_pending->shown) return;
		const float waited = Seconds(Clock::now() - g_pending->asked);
		if (!g_pending->sent && !OpenMap()) {
			RequestMap();
			return;
		}
		if (waited < 3.0f) return;
		logger::warn("Map journey: the map did not open; travelling as usual.");
		const auto proceed = std::move(g_pending->proceed);
		g_pending.reset();
		EndVisuals();
		if (proceed) proceed();
	}

	bool Active() { return g_journey.has_value() || g_pending.has_value(); }

	bool Walking() { return g_journey.has_value() || (g_pending && g_pending->shown); }

	bool Interrupted()
	{
		if (!g_journey) {
			// The map we opened was closed again before the walk could start.
			if (g_pending) {
				const auto proceed = std::move(g_pending->proceed);
				g_pending.reset();
				if (proceed) proceed();
				return true;
			}
			return false;
		}
		if (g_journey->closing) {
			g_journey.reset();  // already arrived
			EndVisuals();
			return true;
		}
		if (!Seamless::Departed()) return false;
		ArriveBehindMap();
		g_checkSky = Clock::now() + std::chrono::milliseconds(1500);
		g_journey.reset();
		EndVisuals();
		return true;
	}

	void Discard()
	{
		g_journey.reset();
		g_pending.reset();
		EndVisuals();
		Seamless::Abort();
	}
}
