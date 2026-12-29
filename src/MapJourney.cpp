#include "MapJourney.h"

#include "MapControls.h"
#include "Seamless.h"
#include "Settings.h"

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
		constexpr float       kDepartAt = 0.6f;        // the player is moved once the camera has settled on the start
		constexpr float       kLoadLimit = 25.0f;      // seconds to wait for the area before giving up
		constexpr float       kFade = 0.5f;            // to black, over the map
		constexpr float       kBlack = 0.4f;           // stays black while the game takes over
		constexpr float       kZoomSpeed = 9.0f;       // wheel notches per second at most

		struct Journey
		{
			RE::BSTSmartPointer<RE::FastTravelConfirmCallback> callback;
			std::uint8_t                                       button{ 0 };
			Proceed                                            proceed{ nullptr };
			RE::ObjectRefHandle                                marker;    // the map's selection at confirmation
			std::int32_t                                       selected{ -1 };
			Plan                                               plan;
			std::vector<float>                                 along;     // distance along plan.path, per point
			float                                              surface{ 0.0f };  // height of a flat map sheet, 0 for a 3D map
			// smooth zoom to a fixed view width
			float                                              zoomStep{ 0.0f };   // what one wheel notch writes to the camera
			float                                              zoomRate{ 0.0f };   // notches per second, + is in
			float                                              zoomSign{ 1.0f };
			float                                              firstWidth{ 0.0f };
			float                                              width{ 0.0f };
			float                                              markWidth{ 0.0f };  // width at the last progress check
			Clock::time_point                                  markTime{};
			bool                                               zoomProbed{ false };
			bool                                               zoomDone{ false };
			// the end of a journey without a loading screen
			std::optional<Clock::time_point>                   fading;
			std::optional<Clock::time_point>                   closing;
			bool                                               departAsked{ false };
			Clock::time_point                                  started{};
			Clock::time_point                                  lastFrame{};
			Clock::time_point                                  lastTrace{};
			RE::NiPoint3                                       offset{};  // camera position minus the point it centres
			bool                                               skip{ false };
			bool                                               queued{ false };  // waiting for the confirmation to run
		};
		std::optional<Journey> g_journey;

		float Seconds(Clock::duration a_duration) { return std::chrono::duration<float>(a_duration).count(); }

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
			const float gain = 1.0f - std::exp(-6.0f * a_delta);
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
			return canvas;
		}

		// The road still to be walked, from the marker onwards; what has been walked disappears.
		void DrawPathAhead(Canvas& a_canvas, RE::NiCamera& a_lens, const Journey& a_journey, std::size_t a_index, const RE::NiPoint3& a_head)
		{
			const auto&       path = a_journey.plan.path;
			const std::size_t step = std::max<std::size_t>(1, path.size() / 600);
			const auto        draw = [&](std::uint32_t a_color, float a_width, float a_alpha) {
				a_canvas.Style(a_width, a_color, a_alpha);
				bool open = false;
				auto add = [&](const RE::NiPoint3& a_point) {
					const auto p = Project(a_lens, a_point);
					// Points far outside the screen are not worth sending to the movie.
					if (!p || p->x < -0.5f || p->x > 1.5f || p->y < -0.5f || p->y > 1.5f) {
						open = false;
						return;
					}
					if (open) a_canvas.Line(a_canvas.X(*p), a_canvas.Y(*p));
					else a_canvas.Move(a_canvas.X(*p), a_canvas.Y(*p));
					open = true;
				};
				add(a_head);
				// Multiples of the step, so that the line does not wobble as the marker advances.
				for (std::size_t i = (a_index / step + 1) * step; i + 1 < path.size(); i += step) add(path[i]);
				add(path.back());
			};
			draw(0x1A140C, a_canvas.Unit() * 1.1f, 75.0f);  // dark edge, readable on snow and forest alike
			draw(0xF2D37A, a_canvas.Unit() * 0.55f, 100.0f);
			if (const auto end = Project(a_lens, path.back())) {
				const float x = a_canvas.X(*end), y = a_canvas.Y(*end), size = a_canvas.Unit() * 0.9f;
				a_canvas.Style(a_canvas.Unit() * 0.3f, 0x1A140C, 100.0f);
				a_canvas.Fill(0xF2D37A);
				a_canvas.Move(x, y - size);
				a_canvas.Line(x + size, y);
				a_canvas.Line(x, y + size);
				a_canvas.Line(x - size, y);
				a_canvas.Line(x, y - size);
				a_canvas.EndFill();
			}
		}

		void DrawTraveller(Canvas& a_canvas, const ScreenPoint& a_at, const std::optional<ScreenPoint>& a_ahead)
		{
			const float x = a_canvas.X(a_at), y = a_canvas.Y(a_at), size = a_canvas.Unit() * 1.6f;
			float       fx = 0.0f, fy = -1.0f;
			if (a_ahead) {
				const float dx = a_canvas.X(*a_ahead) - x, dy = a_canvas.Y(*a_ahead) - y;
				if (const float length = std::hypot(dx, dy); length > 0.01f) {
					fx = dx / length;
					fy = dy / length;
				}
			}
			const float rx = -fy, ry = fx;
			a_canvas.Style(a_canvas.Unit() * 0.35f, 0x1A140C, 100.0f);
			a_canvas.Fill(0xF5ECD2);
			a_canvas.Move(x + fx * size * 1.3f, y + fy * size * 1.3f);
			a_canvas.Line(x - fx * size + rx * size * 0.9f, y - fy * size + ry * size * 0.9f);
			a_canvas.Line(x - fx * size * 0.45f, y - fy * size * 0.45f);
			a_canvas.Line(x - fx * size - rx * size * 0.9f, y - fy * size - ry * size * 0.9f);
			a_canvas.Line(x + fx * size * 1.3f, y + fy * size * 1.3f);
			a_canvas.EndFill();
		}

		void DrawAmbushMark(Canvas& a_canvas, const ScreenPoint& a_at, float a_time)
		{
			const float x = a_canvas.X(a_at), y = a_canvas.Y(a_at);
			const float size = a_canvas.Unit() * (2.6f + 0.5f * std::sin(a_time * 9.0f));
			for (const auto& [color, width] : { std::pair{ 0x1A140Cu, 1.4f }, std::pair{ 0xC0261Cu, 0.8f } }) {
				a_canvas.Style(a_canvas.Unit() * width, color, 100.0f);
				a_canvas.Move(x - size, y - size);
				a_canvas.Line(x + size, y + size);
				a_canvas.Move(x + size, y - size);
				a_canvas.Line(x - size, y + size);
			}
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

		// Eases the zoom towards the wanted width. The mouse wheel is the map's own control for it; to get a
		// smooth motion, one notch is spread over many frames.
		void Zoom(Journey& a_journey, RE::MapMenu* a_map, RE::MapCamera& a_camera, float a_width, float a_delta)
		{
			const auto now = Clock::now();
			a_journey.width = a_width;
			if (a_journey.firstWidth == 0.0f) {
				a_journey.firstWidth = a_journey.markWidth = a_width;
				a_journey.markTime = now;
			}
			if (a_journey.zoomDone) return;

			if (!a_journey.zoomProbed) {
				// Learn what a notch writes, then take it back.
				a_journey.zoomProbed = true;
				const float before = a_camera.zoomInput;
				MapControls::Zoom(a_map, true);
				a_journey.zoomStep = a_camera.zoomInput - before;
				if (std::isfinite(a_journey.zoomStep) && a_journey.zoomStep != 0.0f) a_camera.zoomInput = before;
				else a_journey.zoomStep = 0.0f;
				logger::info("Map journey: one wheel notch writes {:.4f}; view is {:.0f} units wide, wanted {:.0f}.", a_journey.zoomStep, a_width, a_journey.plan.viewWidth);
				return;
			}

			const float error = std::log(a_width / a_journey.plan.viewWidth);  // + means zoom in
			if (std::abs(error) < 0.04f) {
				a_journey.zoomDone = true;
				return;
			}
			const float wanted = std::clamp(error * 10.0f, -kZoomSpeed, kZoomSpeed);
			a_journey.zoomRate += std::clamp(wanted - a_journey.zoomRate, -25.0f * a_delta, 25.0f * a_delta);

			if (Seconds(now - a_journey.markTime) > 0.6f) {
				const float change = std::log(a_width / a_journey.markWidth);
				if (std::abs(change) < 0.005f) {
					a_journey.zoomDone = true;  // the map (mod) does not zoom any further
					return;
				}
				// Zooming in must make the view narrower; if it went the other way, the sign is reversed.
				if ((change > 0.02f && a_journey.zoomRate > 0.0f) || (change < -0.02f && a_journey.zoomRate < 0.0f)) a_journey.zoomSign = -a_journey.zoomSign;
				a_journey.markWidth = a_width;
				a_journey.markTime = now;
			}

			const float notches = a_journey.zoomRate * a_journey.zoomSign * a_delta;
			if (a_journey.zoomStep != 0.0f) {
				const float limit = std::abs(a_journey.zoomStep) * 2.0f;
				a_camera.zoomInput = std::clamp(a_camera.zoomInput + a_journey.zoomStep * notches, -limit, limit);
			} else if (notches != 0.0f) {
				MapControls::Zoom(a_map, notches > 0.0f, std::abs(notches));
			}
		}

		// The game does not redraw the marker icons for a camera moved by a plugin, so they would sit at the
		// wrong places: they are switched off for the journey, through the data the map movie draws from.
		void HideIcons(RE::MapMenu::RUNTIME_DATA2& a_data)
		{
			RE::GFxValue array;
			if (!a_data.mapMovie.IsObject() || !a_data.mapMovie.GetMember("MarkerData", &array) || !array.IsArray()) return;
			for (std::uint32_t i = 0; i < array.GetArraySize(); i += 4) array.SetElement(i, RE::GFxValue(false));
			a_data.mapMovie.Invoke("RefreshMarkers", nullptr, nullptr, 0);
			for (const char* name : { "_markerContainer", "MarkerContainer", "_markerDescriptionHolder" }) {
				RE::GFxValue clip;
				if (a_data.mapMovie.GetMember(name, &clip) && clip.IsDisplayObject()) clip.SetMember("_visible", RE::GFxValue(false));
			}
		}

		// Calls the game's own Game.FadeOutGame(false, true, ...): from black back to the world.
		void FadeInFromBlack()
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm) return;
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> result;
			vm->DispatchStaticCall("Game", "FadeOutGame", RE::MakeFunctionArguments(false, true, kBlack + 0.3f, 0.8f), result);
		}

		// ------------------------------------------------------------------ per frame
		// Behind the black screen: hand the player back to the game and run the arrival (enemies included).
		void ArriveBehindMap()
		{
			if (!g_journey) return;
			const bool loaded = Seamless::Ready();
			logger::info("Map journey: area {} after {:.1f} s; view width {:.0f} -> {:.0f}.", loaded ? "loaded" : "NOT loaded",
				Seamless::SecondsSinceDeparture(), g_journey->firstWidth, g_journey->width);
			Seamless::Finish();
			// The loading screen would have freed the areas left behind; without it, do that here.
			if (auto* tes = RE::TES::GetSingleton(); tes && loaded) tes->PurgeBufferedCells();
			FadeInFromBlack();
			if (g_journey->plan.arrived) g_journey->plan.arrived(loaded);
			g_journey->closing = Clock::now() + std::chrono::milliseconds(static_cast<int>(kBlack * 1000.0f));
		}

		void CloseMap()
		{
			g_journey.reset();
			if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
				queue->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
			}
		}

		void DrawBlack(RE::GFxMovieView& a_movie, float a_alpha)
		{
			auto canvas = OpenCanvas(a_movie);
			if (!canvas) return;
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
				auto  journey = std::move(*g_journey);
				g_journey.reset();
				auto* ui = RE::UI::GetSingleton();
				auto  map = ui ? ui->GetMenu<RE::MapMenu>() : nullptr;
				if (!map || map.get() != journey.callback->mapMenu) return;  // the trip stays armed until it times out
				// The camera moved under the cursor: give the confirmation the selection it was made for.
				if (auto* runtime = map->GetRuntimeData()) runtime->mapMarker = journey.marker;
				if (auto* runtime = map->GetRuntimeData2()) runtime->selectedMarker = journey.selected;
				journey.proceed(journey.callback.get(), journey.button);
			});
		}

		void Advance(RE::MapMenu* a_map)
		{
			if (!g_journey || g_journey->queued) return;
			auto& journey = *g_journey;
			if (a_map != journey.callback->mapMenu) return;

			const auto  now = Clock::now();
			const float delta = std::clamp(Seconds(now - journey.lastFrame), 0.0f, 0.1f);
			journey.lastFrame = now;
			const float time = Seconds(now - journey.started);
			const float hold = journey.plan.encounter ? kHoldEncounter : kHold;
			const float total = kLeadIn + journey.plan.seconds + hold;

			auto* data = a_map->GetRuntimeData2();
			auto* movie = a_map->uiMovie.get();
			auto* state = data ? WorldState(data->camera) : nullptr;
			auto* lens = data ? Lens(data->camera) : nullptr;
			const bool over = journey.skip || time >= total || !movie;

			if (journey.closing) {
				if (data) HideIcons(*data);
				if (movie) DrawBlack(*movie, 1.0f);
				if (now >= *journey.closing) CloseMap();
				return;
			}
			if (journey.fading) {
				const float alpha = std::min(1.0f, Seconds(now - *journey.fading) / kFade);
				if (data) HideIcons(*data);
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

			if (journey.plan.seamless) {
				// Moving the player is game work, not UI work: run it as a task.
				if (!journey.departAsked && (time >= kDepartAt || over)) {
					journey.departAsked = true;
					SKSE::GetTaskInterface()->AddTask([] {
						if (!g_journey) return;
						auto* ui = RE::UI::GetSingleton();
						auto  map = ui ? ui->GetMenu<RE::MapMenu>() : nullptr;
						if (map) Seamless::Depart(map.get(), g_journey->plan.landing);
						if (!Seamless::Departed()) g_journey->plan.seamless = false;
					});
				} else if (Seamless::Departed()) {
					SKSE::GetTaskInterface()->AddTask([] {
						if (g_journey) Seamless::Tick();
					});
					if ((over && Seamless::Ready()) || Seamless::SecondsSinceDeparture() >= kLoadLimit) journey.fading = now;
				}
			} else if (over) {
				journey.queued = true;
				RunConfirmation();
				return;
			}
			if (!state || !lens || !movie) return;

			// Once over (skipped, or the area still loading) the marker rests at its stop.
			const float t = journey.skip ? 1.0f : std::clamp((time - kLeadIn) / journey.plan.seconds, 0.0f, 1.0f);
			const float eased = 0.5f * t + 0.5f * t * t * (3.0f - 2.0f * t);
			const float length = journey.along[journey.plan.stop];
			std::size_t index = 0, ignored = 0;
			const auto  head = PointAt(journey, length * eased, index);
			const auto  ahead = PointAt(journey, std::min(journey.along.back(), length * eased + 1500.0f), ignored);

			Follow(journey, *state, *lens, head, delta);
			const auto  frame = movie->GetVisibleFrameRect();
			const float height = frame.bottom - frame.top;
			const float aspect = height > 1.0f ? (frame.right - frame.left) / height : 16.0f / 9.0f;
			if (const auto width = ViewWidth(*lens, head, aspect)) Zoom(journey, a_map, data->camera, *width, delta);
			HideIcons(*data);

			auto canvas = OpenCanvas(*movie);
			if (!canvas) return;
			DrawPathAhead(*canvas, *lens, journey, index, head);
			const auto at = Project(*lens, head);
			if (at) {
				if (journey.plan.encounter && t >= 1.0f) DrawAmbushMark(*canvas, *at, time);
				else DrawTraveller(*canvas, *at, Project(*lens, ahead));
			}
			if (Settings::Get().debugLog && now - journey.lastTrace >= std::chrono::seconds(1)) {
				journey.lastTrace = now;
				logger::info("Map journey {:.0f}%: marker ({:.0f}, {:.0f}) on screen ({:.2f}, {:.2f}), camera ({:.0f}, {:.0f}, {:.0f})", 100.0f * t, head.x, head.y,
					at ? at->x : -1.0f, at ? at->y : -1.0f, state->currentPosition.x, state->currentPosition.y, state->currentPosition.z);
			}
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

		struct InputHook
		{
			static RE::BSEventNotifyControl thunk(RE::MenuControls* a_this, RE::InputEvent* const* a_event, RE::BSTEventSource<RE::InputEvent*>* a_source)
			{
				// If the map has stopped updating (closed, or covered by another menu), never keep input locked.
				if (!g_journey || Seconds(Clock::now() - g_journey->lastFrame) > 1.0f) return func(a_this, a_event, a_source);
				if (Seconds(Clock::now() - g_journey->started) >= kSkipGuard) {
					for (auto* event = a_event ? *a_event : nullptr; event; event = event->next) {
						if (IsSkipPress(event)) g_journey->skip = true;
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
		REL::Relocation<std::uintptr_t> controls{ RE::VTABLE_MenuControls[0] };
		InputHook::func = controls.write_vfunc(0x1, InputHook::thunk);
		logger::info("Hooked the map for the travel animation.");
	}

	bool Begin(RE::FastTravelConfirmCallback* a_callback, std::uint8_t a_button, Proceed a_proceed, Plan a_plan)
	{
		if (g_journey) return true;  // already walking
		auto* map = a_callback ? a_callback->mapMenu : nullptr;
		if (!map || !a_proceed || a_plan.path.size() < 2 || !map->uiMovie) return false;
		auto* runtime = map->GetRuntimeData();
		auto* data = map->GetRuntimeData2();
		// The offsets of the map's data differ between game versions; do not touch anything unexpected.
		const auto* world = RE::TESForm::LookupByID<RE::TESWorldSpace>(a_plan.world);
		if (!runtime || !data || !world || data->worldSpace != world) {
			logger::info("Map journey: the map is not showing the route's worldspace; travelling as usual.");
			return false;
		}
		if (!data->camera.unk68[0] || !Lens(data->camera)) {
			logger::warn("Map journey: the map camera was not found; travelling as usual.");
			return false;
		}

		Journey journey;
		journey.callback = RE::BSTSmartPointer<RE::FastTravelConfirmCallback>(a_callback);
		journey.button = a_button;
		journey.proceed = a_proceed;
		journey.marker = runtime->mapMarker;
		journey.selected = data->selectedMarker;
		journey.plan = std::move(a_plan);
		journey.plan.stop = std::min(journey.plan.stop, journey.plan.path.size() - 1);

		// Flat paper maps (FWMF and the like) lie on a sheet high above the world.
		const auto* sheetWorld = world;
		for (int i = 0; i < 8 && sheetWorld->parentWorld && sheetWorld->worldMapOffsetData.mapOffsetZ <= 1000.0f; ++i) sheetWorld = sheetWorld->parentWorld;
		if (sheetWorld->worldMapOffsetData.mapOffsetZ > 1000.0f) journey.surface = sheetWorld->worldMapOffsetData.mapOffsetZ;


		// The route is made of 256-unit blocks; average neighbours so the walk does not zigzag.
		auto& path = journey.plan.path;
		const auto raw = path;
		for (std::size_t i = 1; i + 1 < raw.size(); ++i) {
			const std::size_t reach = std::min<std::size_t>({ 3, i, raw.size() - 1 - i });
			RE::NiPoint3      sum{};
			for (std::size_t j = i - reach; j <= i + reach; ++j) sum += raw[j];
			path[i] = sum / static_cast<float>(2 * reach + 1);
		}
		if (journey.surface > 0.0f) {
			for (auto& point : path) point.z = journey.surface;
		}
		journey.along.push_back(0.0f);
		for (std::size_t i = 1; i < path.size(); ++i) {
			journey.along.push_back(journey.along.back() + path[i].GetDistance(path[i - 1]));
		}
		journey.started = journey.lastFrame = Clock::now();
		logger::info("Map journey: {:.0f} units in {:.1f} s{}.", journey.along[journey.plan.stop], journey.plan.seconds,
			journey.plan.seamless ? ", without a loading screen" : "");
		g_journey = std::move(journey);
		return true;
	}

	bool Active() { return g_journey.has_value(); }

	bool Interrupted()
	{
		if (!g_journey) return false;
		if (g_journey->closing) {
			g_journey.reset();  // already arrived
			return true;
		}
		if (!Seamless::Departed()) return false;
		ArriveBehindMap();
		g_journey.reset();
		return true;
	}

	void Discard()
	{
		g_journey.reset();
		Seamless::Abort();
	}
}
