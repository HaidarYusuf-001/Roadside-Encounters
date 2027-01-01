#include "Travel.h"

#include "Api.h"
#include "Convoy.h"
#include "MapJourney.h"
#include "Seamless.h"
#include "TravelPass.h"

#include <RE/F/FastTravelConfirmCallback.h>
#include <RE/M/MapMenu.h>

#include "Encounter.h"
#include "Planner.h"
#include "Roads.h"

namespace Travel
{
	namespace
	{
		using Clock = std::chrono::steady_clock;
		using namespace std::chrono_literals;

		constexpr RE::FormID    kMapMarkerBase = 0x00000010;
		constexpr float         kArrivalTolerance = 1200.0f;
		constexpr std::uint32_t kRedirectRecord = 'MOVE';
		constexpr float         kCameraAway = 1500.0f;     // farther than any follow camera: a travel camera is still flying
		constexpr float         kCityReach = 40000.0f;     // a walled city's own exit is never farther than this

		enum class State
		{
			Idle,
			Travelling,  // a plan is armed, waiting for the arrival
			Arrived      // the encounter (or clock change) happens shortly
		};

		struct Trip
		{
			RE::FormID                       marker{ 0 };    // what the game was asked to travel to
			RE::NiPointer<RE::TESObjectREFR> landing;        // the reference that decides where the player lands
			RE::NiPoint3                     originalPos{};  // of the landing reference
			RE::NiPoint3                     originalAngle{};
			RE::FormID                       originalWorld{ 0 };  // differs from the trip's for a walled city
			RE::NiPointer<RE::TESObjectREFR> alsoMoved;      // moved along with it, for mods that aim elsewhere
			RE::NiPoint3                     alsoPos{};
			RE::NiPoint3                     alsoAngle{};
			bool                             redirected{ false };
			bool                             sawFlight{ false };
			RE::FormID                       world{ 0 };     // root worldspace of the trip
			RE::NiPoint3                     origin{};
			RE::NiPoint3                     expected{};     // where the player should end up
			Encounter::Plan                  encounter;      // empty for a quiet trip
			std::string                      place;          // for the on-screen message
			float                            startHours{ 0.0f };
			float                            travelHours{ -1.0f };  // < 0: leave the clock to the game
			float                            roadHours{ 0.0f };     // used when we do the travel ourselves
			float                            roadHoursFull{ 0.0f };  // the same for the whole road
			bool                             seamless{ false };
			bool                             carriage{ false };
			Convoy::Crew                     crew;           // carriage travel: what to leave at the ambush
			std::vector<Convoy::Spot>        cartSpots;      // on the road, a little short of the ambush
			// what the journey screen asks about, and what is needed to go on instead
			std::string                      encounterId;    // from an encounter file, empty: random
			bool                             event{ false };
			bool                             answered{ false };  // the journey screen has had its say
			int                              runChance{ 0 };
			RE::NiPoint3                     finalExpected{};
			RE::FormID                       finalWorld{ 0 };
			float                            fullHours{ -1.0f };  // the whole road
			float                            hoursPerUnit{ 0.0f };
		};
		struct Announcement
		{
			std::string title, text, stopLabel, continueLabel;
			bool        canRun{ true };
		};
		Announcement g_announce;  // of the last evaluated encounter
		RE::FormID g_passThrough{ 0 };  // our own repeat of a held Game.FastTravel

		std::recursive_mutex g_lock;  // the script native may run off the main thread
		State                g_state{ State::Idle };
		Trip                 g_trip;
		Clock::time_point    g_since{};
		Clock::time_point    g_settledSince{};  // arrived, loaded and the camera back since
		std::mt19937         g_rng{ std::random_device{}() };
		int                  g_mismatches{ 0 };

		// The last trip that was evaluated, so that later stages of the same travel do not roll again.
		RE::FormID        g_decidedMarker{ 0 };
		RE::FormID        g_decidedLanding{ 0 };
		Clock::time_point g_decidedAt{};

		// Where the player last stood outdoors: the worldspace itself (a city stays a city), and per map.
		RE::FormID                                   g_lastExteriorWorld{ 0 };
		RE::NiPoint3                                 g_lastExteriorPos{};
		std::unordered_map<RE::FormID, RE::NiPoint3> g_lastOutdoor;

		struct MovedRef
		{
			RE::FormID   ref{ 0 };
			RE::NiPoint3 pos{};
			RE::NiPoint3 angle{};
			RE::FormID   world{ 0 };
		};
		std::vector<MovedRef> g_restoreAfterLoad;

		// Moves a reference, into another worldspace if need be (the landing of a walled city onto the road outside).
		void Relocate(RE::TESObjectREFR& a_ref, RE::FormID a_world, const RE::NiPoint3& a_pos, const RE::NiPoint3& a_angle)
		{
			auto*       world = a_world ? RE::TESForm::LookupByID<RE::TESWorldSpace>(a_world) : nullptr;
			const auto* current = a_ref.GetWorldspace();
			if (world && current != world) {
				// The game's own move; CommonLib keeps it private.
				using Move = void(RE::TESObjectREFR*, const RE::ObjectRefHandle&, RE::TESObjectCELL*, RE::TESWorldSpace*, const RE::NiPoint3&,
					const RE::NiPoint3&);
				static REL::Relocation<Move*> move{ RELOCATION_ID(56227, 56626) };
				move(&a_ref, RE::ObjectRefHandle{}, nullptr, world, a_pos, a_angle);
			} else {
				a_ref.SetPosition(a_pos);
				a_ref.SetAngle(a_angle);
			}
		}

		std::mutex  g_statusLock;
		std::string g_lastPlan{ "No trip yet." };
		std::string g_stateText{ "idle" };
		std::atomic_bool g_redirectDisabled{ false };
		std::atomic_bool g_scriptHook{ false };
		std::atomic_bool g_skyAbove{ false };

		void SetState(State a_state)
		{
			g_state = a_state;
			g_since = Clock::now();
			std::scoped_lock l{ g_statusLock };
			g_stateText = a_state == State::Idle ? "idle" : (a_state == State::Travelling ? "travelling" : "arrived");
		}

		void Report(std::string a_text)
		{
			logger::info("{}", a_text);
			std::scoped_lock l{ g_statusLock };
			g_lastPlan = std::move(a_text);
		}

		void Hud(const std::string& a_text)
		{
			if (Settings::Get().notify) RE::SendHUDMessage::ShowHUDMessage(a_text.c_str());
		}

		float Dist2D(const RE::NiPoint3& a, const RE::NiPoint3& b) { return std::hypot(a.x - b.x, a.y - b.y); }

		float Rand(float a_min, float a_max) { return std::uniform_real_distribution<float>(a_min, a_max)(g_rng); }

		// Walled cities share the coordinates of the worldspace whose landscape they use.
		RE::TESWorldSpace* RootWorld(RE::TESWorldSpace* a_world)
		{
			for (int i = 0; a_world && i < 8; ++i) {
				if (!a_world->parentWorld || !a_world->parentUseFlags.any(RE::TESWorldSpace::ParentUseFlag::kUseLandData)) break;
				a_world = a_world->parentWorld;
			}
			return a_world;
		}

		// ------------------------------------------------------------------ map locations
		struct Place
		{
			RE::BGSLocation* location{ nullptr };
			RE::FormID       world{ 0 };
			RE::NiPoint3     pos{};
			float            safeFactor{ 0.0f };  // > 0: no ambush around it
			bool             banditCamp{ false };
		};
		std::vector<Place> g_places;
		bool               g_placesBuilt{ false };

		void BuildPlaces()
		{
			g_placesBuilt = true;
			g_places.clear();
			auto* data = RE::TESDataHandler::GetSingleton();
			if (!data) return;
			for (auto* location : data->GetFormArray<RE::BGSLocation>()) {
				if (!location) continue;
				Place place;
				place.location = location;
				if (location->HasKeywordString("LocTypeCity")) place.safeFactor = 1.0f;
				else if (location->HasKeywordString("LocTypeTown")) place.safeFactor = 0.67f;
				else if (location->HasKeywordString("LocTypeSettlement")) place.safeFactor = 0.5f;
				location->ForEachKeyword([&](RE::BGSKeyword* a_keyword) {
					const char* id = a_keyword ? a_keyword->GetFormEditorID() : nullptr;
					if (id && fta::LowerAscii(id).find("bandit") != std::string::npos) place.banditCamp = true;
					return RE::BSContainer::ForEachResult::kContinue;
				});
				if (place.safeFactor <= 0.0f && !place.banditCamp) continue;
				const auto marker = location->worldLocMarker.get();
				if (!marker) continue;
				auto* world = RootWorld(marker->GetWorldspace());
				if (!world) continue;
				place.world = world->GetFormID();
				place.pos = marker->GetPosition();
				g_places.push_back(place);
				// A walled city whose marker sits inside it must also keep ambushes away on the open map.
				if (place.safeFactor > 0.0f && world->parentWorld) {
					place.world = RootWorld(world->parentWorld)->GetFormID();
					g_places.push_back(place);
				}
			}
			logger::info("{} towns and bandit locations with a map position.", g_places.size());
		}

		// ------------------------------------------------------------------ redirect
		void RestoreLanding(const char* a_reason)
		{
			if (g_trip.redirected && g_trip.landing) {
				Relocate(*g_trip.landing, g_trip.originalWorld, g_trip.originalPos, g_trip.originalAngle);
				logger::info("Landing reference {:08X} put back ({}).", g_trip.landing->GetFormID(), a_reason);
			}
			if (g_trip.redirected && g_trip.alsoMoved) {
				g_trip.alsoMoved->SetPosition(g_trip.alsoPos);
				g_trip.alsoMoved->SetAngle(g_trip.alsoAngle);
			}
			g_trip.redirected = false;
			g_trip.landing.reset();
			g_trip.alsoMoved.reset();
		}

		void Cancel(const char* a_reason)
		{
			RestoreLanding(a_reason);
			if (g_trip.carriage) TravelPass::Ended();
			g_trip = Trip{};
			SetState(State::Idle);
		}

		// Skyrim lands on a map marker's unkeyed Linked Ref (usually an XMarkerHeading) when it has one.
		RE::TESObjectREFR* LandingReference(RE::TESObjectREFR* a_marker)
		{
			if (!a_marker) return nullptr;
			const auto* base = a_marker->GetBaseObject();
			if (base && base->GetFormID() == kMapMarkerBase) {
				if (auto* linked = a_marker->GetLinkedRef(nullptr)) return linked;
			}
			return a_marker;
		}

		// ------------------------------------------------------------------ start of a trip
		struct Start
		{
			RE::NiPoint3 pos{};
			std::string  how;
		};

		bool IsChildOf(const RE::TESWorldSpace* a_world, const RE::TESWorldSpace* a_parent)
		{
			for (int i = 0; a_world && i < 8; ++i) {
				a_world = a_world->parentWorld;
				if (a_world == a_parent) return true;
			}
			return false;
		}

		// Where the gates of a walled city come out on the map around it: the one nearest to where fast travel
		// lands inside. A trip into the city is a trip along the road to that gate.
		std::optional<RE::NiPoint3> CityGate(RE::TESWorldSpace* a_city, const RE::NiPoint3& a_near)
		{
			auto* outside = a_city ? a_city->parentWorld : nullptr;
			if (!outside || !a_city->persistentCell) return std::nullopt;
			std::optional<RE::NiPoint3> best;
			a_city->persistentCell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				if (a_ref && !a_ref->IsDisabled()) {
					const auto* teleport = a_ref->extraList.GetByType<RE::ExtraTeleport>();
					if (teleport && teleport->teleportData) {
						const auto other = teleport->teleportData->linkedDoor.get();
						const auto at = teleport->teleportData->position;
						if (other && other->GetWorldspace() == outside && (!best || Dist2D(at, a_near) < Dist2D(*best, a_near))) best = at;
					}
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			return best;
		}

		// Walled cities are worldspaces of their own, so a trip out of one has no road to follow from where
		// the player stands. It starts where fast travel to that city lands, or else outside its gate.
		// Returns nothing for worldspaces that are not a place inside a_map.
		std::optional<Start> CityExit(RE::PlayerCharacter* a_player, RE::TESWorldSpace* a_world, const RE::NiPoint3& a_position, RE::TESWorldSpace* a_map)
		{
			if (IsChildOf(a_map, a_world)) return std::nullopt;  // travelling into a city is not a way out of one
			const bool child = IsChildOf(a_world, a_map);

			// Where the load doors of this worldspace come out on the map.
			std::vector<RE::NiPoint3> gates;
			auto visit = [&](RE::TESObjectREFR* a_ref) {
				if (a_ref && !a_ref->IsDisabled()) {
					const auto* teleport = a_ref->extraList.GetByType<RE::ExtraTeleport>();
					if (teleport && teleport->teleportData) {
						const auto other = teleport->teleportData->linkedDoor.get();
						if (other && other->GetWorldspace() == a_map) gates.push_back(teleport->teleportData->position);
					}
				}
				return RE::BSContainer::ForEachResult::kContinue;
			};
			if (a_world->persistentCell) a_world->persistentCell->ForEachReference(visit);
			if (auto* tes = RE::TES::GetSingleton(); tes && a_player->GetWorldspace() == a_world) {
				tes->ForEachReferenceInRange(a_player, kCityReach, visit);
			}
			if (!child && gates.empty()) return std::nullopt;

			// 1. The city's own fast travel point.
			int depth = 0;
			for (auto* location = a_player->GetCurrentLocation(); location && depth < 4; location = location->parentLoc, ++depth) {
				if (location->HasKeywordString("LocTypeHold")) break;
				const auto marker = location->worldLocMarker.get();
				const auto* landing = LandingReference(marker.get());
				if (!landing || landing->GetWorldspace() != a_map) continue;
				const auto pos = landing->GetPosition();
				if (child && Dist2D(pos, a_position) > kCityReach) continue;
				const char* name = location->GetName();
				return Start{ pos, std::format("the fast travel point of {}", name && *name ? name : "this city") };
			}
			// 2. The nearest gate.
			if (!gates.empty()) {
				const auto nearest = std::min_element(gates.begin(), gates.end(),
					[&](const auto& a, const auto& b) { return Dist2D(a, a_position) < Dist2D(b, a_position); });
				return Start{ *nearest, "the city gate" };
			}
			// 3. Where the player last stood on the map, then the same spot on the parent map.
			if (const auto it = g_lastOutdoor.find(a_map->GetFormID()); it != g_lastOutdoor.end() && Dist2D(it->second, a_position) <= kCityReach) {
				return Start{ it->second, "where you entered" };
			}
			return Start{ a_position, "your position" };
		}

		// ------------------------------------------------------------------ planning
		void MarkDecided(const RE::TESObjectREFR* a_marker, const RE::TESObjectREFR* a_landing)
		{
			g_decidedMarker = a_marker ? a_marker->GetFormID() : 0;
			g_decidedLanding = a_landing ? a_landing->GetFormID() : 0;
			g_decidedAt = Clock::now();
		}

		// Called once per trip, before the engine starts it.
		// What the last evaluation would show on the map: the road travelled, and whether it ends in an encounter.
		MapJourney::Plan g_shown;

		void Show(const fta::Route& a_route, std::size_t a_last, const RE::NiPoint3* a_end)
		{
			g_shown.path.clear();
			auto add = [&](std::size_t a_index) {
				const auto& p = a_route.points[a_index].pos;
				g_shown.path.push_back({ p.x, p.y, p.z });
			};
			for (std::size_t i = 0; i <= a_last && i < a_route.points.size(); ++i) add(i);
			if (a_end) g_shown.path.push_back(*a_end);
			g_shown.stop = g_shown.path.empty() ? 0 : g_shown.path.size() - 1;
			// The rest of the road stays drawn, so an ambush is not given away by where the line ends.
			for (std::size_t i = a_last + 1; i < a_route.points.size(); ++i) add(i);
		}

		void Evaluate(RE::TESObjectREFR* a_marker, const char* a_source)
		{
			const auto& settings = Settings::Get();
			auto*       player = RE::PlayerCharacter::GetSingleton();
			if (!settings.enabled || !player || !a_marker || a_marker->As<RE::Actor>()) return;
			// A travel mod may pass the same confirmation on again, seconds later: the plan stands.
			if (g_state != State::Idle && g_trip.marker == a_marker->GetFormID()) return;
			if (g_state == State::Travelling) Cancel("replaced by another trip");
			if (g_state != State::Idle) return;
			auto* landing = LandingReference(a_marker);
			if (!landing || landing->As<RE::Actor>()) return;

			MarkDecided(a_marker, landing);

			const auto db = Roads::Get();
			if (!db) {
				Report("The road database is not ready yet; this trip is left unchanged.");
				Hud("Roadside Encounters: still reading your plugins.");
				return;
			}

			// Where the trip starts: the player, or the last place outdoors.
			auto*        here = player->GetWorldspace();
			RE::NiPoint3 origin = player->GetPosition();
			const auto*  cell = player->GetParentCell();
			if (!here || (cell && cell->IsInteriorCell())) {
				here = g_lastExteriorWorld ? RE::TESForm::LookupByID<RE::TESWorldSpace>(g_lastExteriorWorld) : nullptr;
				origin = g_lastExteriorPos;
			}
			auto*       world = landing->GetWorldspace();
			auto        destination = landing->GetPosition();
			auto*       cityWorld = world;
			const auto  inCity = destination;
			// Into a walled city from somewhere else: plan the road to its gate.
			if (world && world != here) {
				if (const auto gate = CityGate(world, destination)) {
					destination = *gate;
					world = world->parentWorld;
					logger::info("The destination is inside a city; the road leads to its gate at ({:.0f}, {:.0f}).", destination.x, destination.y);
				}
			}
			std::string from;
			bool        connected = here && world && here == world;
			if (here && world && !connected) {
				if (const auto exit = CityExit(player, here, origin, world)) {
					origin = exit->pos;
					from = exit->how;
					connected = true;
				} else {
					connected = RootWorld(here) == world;
				}
			}
			if (!connected || !std::isfinite(destination.x) || !std::isfinite(destination.y)) {
				Report(std::format("{}: start and destination are not in the same open worldspace; left unchanged.", a_source));
				return;
			}
			if (!from.empty()) logger::info("The trip starts at {} ({:.0f}, {:.0f}).", from, origin.x, origin.y);
			const auto* roads = db->FindWorld(Roads::KeyFor(*db, world));
			if (!roads) {
				Report(std::format("{}: no road data for this worldspace; left unchanged.", a_source));
				return;
			}
			const auto route = fta::FindRoute(*roads, { origin.x, origin.y, origin.z }, { destination.x, destination.y, destination.z });
			if (!route || route->points.size() < 2) {
				Report(std::format("{}: no route could be found; left unchanged.", a_source));
				return;
			}

			g_shown.world = world->GetFormID();
			Show(*route, route->points.size() - 1, nullptr);

			auto* calendar = RE::Calendar::GetSingleton();
			const float hourNow = calendar ? calendar->GetHour() : 12.0f;
			const float hoursPer = 1.0f / std::max(1.0f, settings.unitsPerGameHour);

			Trip trip;
			trip.marker = a_marker->GetFormID();
			trip.world = world->GetFormID();
			trip.origin = origin;
			trip.expected = destination;
			trip.startHours = calendar ? calendar->GetHoursPassed() : 0.0f;
			trip.hoursPerUnit = hoursPer;
			if (settings.simulateTime) trip.travelHours = trip.fullHours = route->length * hoursPer;
			// Where the trip ends if the player runs from the ambush, or passes an event by.
			trip.finalWorld = cityWorld != world ? RootWorld(cityWorld)->GetFormID() : trip.world;
			trip.finalExpected = cityWorld != world ? inCity : destination;

			// A quiet trip is watched as well: later stages of the same travel must not roll again.
			auto quiet = [&](const std::string& a_why) {
				Report(std::format("{}: {}", a_source, a_why));
				if (!settings.dryRun) {
					// Without an encounter the player arrives inside the city, where the marker is.
					if (cityWorld != world) {
						trip.world = RootWorld(cityWorld)->GetFormID();
						trip.expected = inCity;
					}
					trip.landing.reset(landing);
					g_trip = std::move(trip);
					SetState(State::Travelling);
				}
			};

			if (Dist2D(origin, destination) < settings.minTripDistance) return quiet("trip too short for an encounter.");

			if (!g_placesBuilt) BuildPlaces();
			std::vector<fta::Zone> safe;
			bool                   campNear = false;
			float                  campAlong = 0.0f;
			float                  campDistance = settings.campRadius;
			std::string            campName;
			for (const auto& place : g_places) {
				if (place.world != trip.world) continue;
				if (place.safeFactor > 0.0f) safe.push_back({ place.pos.x, place.pos.y, settings.safeZoneRadius * place.safeFactor });
				if (settings.campsEnabled && place.banditCamp && !place.location->IsCleared()) {
					std::size_t index = 0;
					const float distance = fta::Closest(*route, { place.pos.x, place.pos.y, place.pos.z }, index);
					if (distance <= campDistance) {
						campNear = true;
						campDistance = distance;
						campAlong = route->points[index].along;
						campName = place.location->GetName() ? place.location->GetName() : "a bandit camp";
					}
				}
			}

			const bool atCamp = campNear && Rand(0.0f, 100.0f) < settings.campAmbushShare;
			auto       ambush = fta::PickAmbush(*roads, *route, settings.ambushMinFraction, settings.ambushMaxFraction, safe,
					  atCamp ? std::optional<float>(campAlong) : std::nullopt, g_rng);
			if (!ambush) return quiet("no open stretch of road along this route.");
			// Too close to the start, the arrival could not be told apart from not having left yet.
			const RE::NiPoint3 landingPos{ ambush->landing.x, ambush->landing.y, ambush->landing.z + settings.landingClearance };
			if (Dist2D(landingPos, origin) < 3000.0f) return quiet("the road leads back past the start; no encounter.");

			const float hoursToAmbush = ambush->along * hoursPer;
			const bool  night = fta::IsNightHour(hourNow + hoursToAmbush, settings.nightStartHour, settings.nightEndHour);

			fta::ChanceInput input;
			input.chanceDay = settings.chanceDay;
			input.chanceNight = settings.chanceNight;
			input.night = night;
			input.longerTripsRiskier = settings.longerTripsRiskier;
			input.routeLength = route->length;
			if (settings.followerScaling) {
				input.followers = static_cast<int>(Encounter::Followers(player).size());
				input.followerBonus = settings.followerBonusPercent;
			}
			if (campNear) input.campBonus = settings.campBonusPercent;
			const float chance = settings.forceAmbush ? 100.0f : fta::ComputeChance(input);
			const float roll = Rand(0.0f, 100.0f);
			const auto  odds = std::format("chance {:.0f}%, rolled {:.0f}, {}{}{}", chance, roll, night ? "night" : "day",
				input.followers ? std::format(", {} follower(s)", input.followers) : "", campNear ? std::format(", near {}", campName) : "");
			const bool safeAsked = Api::TakeSafe();
			const bool rolled = !safeAsked && (roll < chance || Api::Forced());

			// Encounters from other mods' files come before the random group.
			std::optional<Api::Chosen> pack;
			if (!safeAsked) {
				const fta::PackContext context{ night, static_cast<int>(player->GetLevel()), landingPos.x, landingPos.y, rolled };
				pack = Api::Choose(context, world, settings.mapJourney && !g_skyAbove, g_rng);
			}
			Api::ClearForced();
			if (!rolled && !pack) {
				Hud("The road is quiet.");
				return quiet(safeAsked ? "safe road (another mod asked for it)." : "safe road (" + odds + ").");
			}

			if (pack) {
				trip.encounter.enemies = pack->actors;
				trip.encounter.peaceful = pack->peaceful;
				trip.encounterId = pack->id;
				trip.event = pack->event;
			} else {
				int count = std::uniform_int_distribution<int>(settings.minEnemies, std::max(settings.minEnemies, settings.maxEnemies))(g_rng);
				if (night) count += settings.nightExtraEnemies;
				Pool::Request request;
				request.center = ambush->landing;
				request.night = night;
				request.playerLevel = player->GetLevel();
				request.count = count;
				trip.encounter.enemies = Pool::Choose(*db, *roads, request, g_rng);
				if (trip.encounter.enemies.empty()) return quiet("nothing dangerous lives along this road (check the enemy types in the menu).");
			}
			if (!trip.encounter.enemies.empty()) {
				trip.encounter.spots = fta::PickSpawnSpots(*roads, *route, *ambush, static_cast<int>(trip.encounter.enemies.size()), g_rng);
				if (trip.encounter.spots.empty()) {
					trip.encounter = {};
					return quiet("no open ground for an encounter here.");
				}
			}
			std::vector<fta::Threat> threats;
			for (const auto& enemy : trip.encounter.enemies) threats.push_back(enemy.threat);
			trip.runChance = pack && pack->runChance >= 0 ? pack->runChance : fta::RunChance(threats, settings.runChance, night);
			g_announce = {};
			if (pack) g_announce = { pack->title, pack->text, pack->stopLabel, pack->continueLabel, pack->canRun };
			trip.encounter.faceTo_x = landingPos.x;
			trip.encounter.faceTo_y = landingPos.y;
			trip.place = atCamp ? campName : std::string();
			if (settings.simulateTime) trip.travelHours = hoursToAmbush;

			std::string who;
			for (const auto& enemy : trip.encounter.enemies) who += (who.empty() ? "" : ", ") + enemy.name;
			if (!trip.encounterId.empty()) who += (who.empty() ? "[" : " [") + trip.encounterId + "]";
			const auto plan = std::format("{}: ENCOUNTER ({}) at {:.0f}% of a {:.0f}-unit route, point ({:.0f}, {:.0f}, {:.0f}): {}", a_source, odds,
				100.0f * ambush->along / std::max(1.0f, route->length), route->length, landingPos.x, landingPos.y, landingPos.z, who);

			auto showEncounter = [&] {
				Show(*route, ambush->index, &landingPos);
				g_shown.encounter = true;
			};
			if (settings.dryRun) {
				showEncounter();
				Report("[dry run] " + plan);
				Hud("[dry run] an encounter was planned.");
				return;
			}
			if (g_redirectDisabled) {
				Report("Redirecting is switched off for this session (see the log); " + plan);
				return;
			}

			trip.landing.reset(landing);
			trip.originalPos = landing->GetPosition();
			trip.originalAngle = landing->GetAngle();
			trip.originalWorld = cityWorld ? cityWorld->GetFormID() : 0;
			trip.expected = landingPos;
			trip.redirected = true;
			Relocate(*landing, world->GetFormID(), landingPos, { 0.0f, 0.0f, ambush->heading });
			// Sky Above aims at the other reference: the map marker itself, or for a carriage destination that is
			// not a map marker, the linked reference. Without it the marker stays put, or its icon would show
			// at the ambush.
			RE::TESObjectREFR* other = g_skyAbove && a_marker != landing && a_marker->GetWorldspace() == world ? a_marker : nullptr;
			if (!other && g_skyAbove) {
				auto* linked = a_marker->GetLinkedRef(nullptr);
				if (linked && !linked->As<RE::Actor>() && linked->GetWorldspace() == world) other = linked;
			}
			if (other) {
				trip.alsoMoved.reset(other);
				trip.alsoPos = other->GetPosition();
				trip.alsoAngle = other->GetAngle();
				other->SetPosition(landingPos);
				if (other != a_marker) other->SetAngle({ 0.0f, 0.0f, ambush->heading });
			}
			const bool applied = landing->GetWorldspace() == world && Dist2D(landing->GetPosition(), landingPos) <= 8.0f;
			// Where a carriage would pull up: back along the road, out of the fight.
			for (std::size_t back = ambush->index; back > 0; --back) {
				const float distance = ambush->along - route->points[back].along;
				if (distance < 1600.0f) continue;
				if (distance > 3600.0f && !trip.cartSpots.empty()) break;
				const RE::NiPoint3 pos{ route->points[back].pos.x, route->points[back].pos.y, route->points[back].pos.z };
				trip.cartSpots.push_back({ pos, std::atan2(landingPos.x - pos.x, landingPos.y - pos.y) });
			}
			g_trip = std::move(trip);
			if (!applied) {
				Cancel("the destination could not be moved");
				Report(std::format("{}: the destination reference could not be moved; left unchanged.", a_source));
				return;
			}
			SetState(State::Travelling);
			showEncounter();
			Report(plan);
		}

		bool AlreadyDecided(RE::FormID a_marker)
		{
			return Clock::now() - g_decidedAt < 180s && (a_marker == g_decidedMarker || a_marker == g_decidedLanding);
		}

		// ------------------------------------------------------------------ arrival
		bool IsAt(RE::PlayerCharacter* a_player, float a_tolerance)
		{
			auto* world = RootWorld(a_player->GetWorldspace());
			return world && world->GetFormID() == g_trip.world && Dist2D(a_player->GetPosition(), g_trip.expected) <= a_tolerance;
		}

		float Tolerance() { return g_trip.redirected ? kArrivalTolerance : 4000.0f; }

		// Cinematic travel mods (Sky Above) move the player first and bring the camera in afterwards.
		bool InFlight(const RE::PlayerCharacter* a_player)
		{
			const auto* camera = RE::Main::WorldRootCamera();
			if (camera && camera->world.translate.GetDistance(a_player->GetPosition()) > kCameraAway) return true;
			const auto* controls = RE::ControlMap::GetSingleton();
			return controls && !controls->IsMovementControlsEnabled();
		}

		void Arrive(const char* a_how)
		{
			g_mismatches = 0;
			logger::info("Arrived ({}).", a_how);
			g_settledSince = Clock::now();
			SetState(State::Arrived);
		}

		void Miss()
		{
			const bool  redirected = g_trip.redirected;
			const auto* player = RE::PlayerCharacter::GetSingleton();
			const float off = player ? Dist2D(player->GetPosition(), g_trip.expected) : 0.0f;
			Cancel("the game went somewhere else");
			if (!redirected) return;
			Report(std::format("The game did not land at the encounter point (off by {:.0f} units); encounter cancelled.", off));
			if (++g_mismatches >= 3) {
				g_redirectDisabled = true;
				Report("Three trips in a row ignored the encounter point; redirecting is off until a game is loaded. Another travel mod may be overriding it.");
			}
		}

		void ApplyClock()
		{
			auto* calendar = RE::Calendar::GetSingleton();
			if (g_trip.travelHours < 0.0f || !calendar || !calendar->gameDaysPassed || !calendar->gameHour) return;
			float delta = g_trip.startHours + g_trip.travelHours - calendar->GetHoursPassed();
			// Never turn the hour of day below zero; the engine handles rolling over midnight forwards only.
			delta = std::max(delta, -calendar->gameHour->value);
			if (std::fabs(delta) < 0.02f) return;
			calendar->gameDaysPassed->value += delta / 24.0f;
			calendar->rawDaysPassed += delta / 24.0f;
			calendar->gameHour->value += delta;
			logger::info("Travel took {:.1f} h (clock adjusted by {:+.1f} h).", g_trip.travelHours, delta);
		}

		// The engine did not travel, so report the arrival to scripts and other mods ourselves.
		void SendTravelEnd(float a_hours)
		{
			auto* holder = RE::ScriptEventSourceHolder::GetSingleton();
			auto* vm = RE::SkyrimVM::GetSingleton();
			auto* source = holder ? holder->AsTESFastTravelEndEventSource() : nullptr;
			auto* scripts = vm ? vm->AsTESFastTravelEndEventSink() : nullptr;
			if (!source || !scripts) return;
			// The accessor is only trusted if the script system really listens to this source.
			const bool known = std::find(source->sinks.begin(), source->sinks.end(), scripts) != source->sinks.end() ||
				std::find(source->pendingRegisters.begin(), source->pendingRegisters.end(), scripts) != source->pendingRegisters.end();
			if (!known) return;
			RE::TESFastTravelEndEvent event{ a_hours, 0 };
			source->SendEvent(&event);
		}

		// Road points come from coarse data, and a landing can sit at the foot of an arched bridge or on
		// uneven ground: with the area loaded, put the player on top of whatever is really there. Only upwards.
		void LiftOntoGround(RE::PlayerCharacter* a_player)
		{
			auto*       cell = a_player->GetParentCell();
			auto*       tes = RE::TES::GetSingleton();
			const auto  pos = a_player->GetPosition();
			if (!cell || !cell->IsExteriorCell() || !tes) return;

			float ground = -FLT_MAX;
			if (float land = 0.0f; tes->GetLandHeight(pos, land)) ground = land;
			// Rocks, stairs, bridges: rays downwards from within the body (higher up they would find roofs
			// and arches), at the feet and round them, as a slope is higher on one side.
			if (auto* world = cell->GetbhkWorld()) {
				const float scale = RE::bhkWorld::GetWorldScale();
				const float top = pos.z + 120.0f, bottom = pos.z - 100.0f;
				RE::CFilter filter{};
				a_player->GetCollisionFilterInfo(filter);
				filter.SetCollisionLayer(RE::COL_LAYER::kCharController);
				const std::array<std::pair<float, float>, 5> around{ { { 0.0f, 0.0f }, { 28.0f, 0.0f }, { -28.0f, 0.0f }, { 0.0f, 28.0f }, { 0.0f, -28.0f } } };
				const RE::BSReadLockGuard guard(world->worldLock);
				for (const auto& [dx, dy] : around) {
					RE::bhkPickData pick;
					pick.rayInput.from = RE::hkVector4((pos.x + dx) * scale, (pos.y + dy) * scale, top * scale, 0.0f);
					pick.rayInput.to = RE::hkVector4((pos.x + dx) * scale, (pos.y + dy) * scale, bottom * scale, 0.0f);
					pick.rayInput.filterInfo = filter;
					if (world->PickObject(pick) && pick.rayOutput.HasHit()) {
						ground = std::max(ground, top + (bottom - top) * pick.rayOutput.hitFraction);
					}
				}
			}
			const float rise = ground + 4.0f - pos.z;
			logger::info("Ground check: the surface is {:.0f} units above the player's feet.", rise - 4.0f);
			if (!(rise > 6.0f) || rise > 150.0f) return;
			const RE::NiPoint3 up{ pos.x, pos.y, pos.z + rise };
			a_player->SetPosition(up, true);
			if (auto* controller = a_player->GetCharController()) {
				controller->SetLinearVelocityImpl(RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f));
				controller->fallStartHeight = up.z;
				controller->fallTime = 0.0f;
			}
			logger::info("Lifted the player onto the surface ({:.0f} units).", rise);
		}

		// Collision can settle a moment after the arrival: look once more when the map is gone.
		struct Recheck
		{
			Clock::time_point due{};
			RE::NiPoint3      pos{};
		};
		std::optional<Recheck> g_recheck;

		void CheckGroundAgain(RE::PlayerCharacter* a_player)
		{
			if (!g_recheck || MapJourney::Active()) return;
			if (Clock::now() < g_recheck->due) return;
			// Not if the player has already walked off.
			if (Dist2D(a_player->GetPosition(), g_recheck->pos) < 100.0f) LiftOntoGround(a_player);
			g_recheck.reset();
		}

		void RunArrival(RE::PlayerCharacter* a_player)
		{
			RestoreLanding("arrived");  // only now: a travel camera may aim at it until it lands
			g_decidedAt = Clock::now();
			ApplyClock();
			if (g_trip.redirected || g_trip.seamless) {
				LiftOntoGround(a_player);
				g_recheck = Recheck{ Clock::now() + std::chrono::milliseconds(2500), a_player->GetPosition() };
			}
			if (g_trip.seamless) Convoy::Refresh(g_trip.crew);
			if (g_trip.seamless) SendTravelEnd(std::max(0.0f, g_trip.travelHours));
			if (g_trip.carriage) {
				TravelPass::Tick(a_player);  // travel-pack mods have just had their say
				TravelPass::Ended();
			}
			if (!g_trip.encounterId.empty()) Api::MarkDone(g_trip.encounterId);
			if (!g_trip.encounter.enemies.empty() || !g_trip.encounterId.empty()) {
				Api::Send(Api::kEncounterStarted, g_trip.encounterId, static_cast<float>(g_trip.encounter.enemies.size()));
			}
			if (!g_trip.encounter.enemies.empty()) {
				Encounter::BeginImmunity(a_player);
				const int spawned = Encounter::Spawn(a_player, g_trip.encounter);
				Report(std::format("Encounter: {} of {} enemies appeared.", spawned, g_trip.encounter.enemies.size()));
				Convoy::Place(g_trip.crew, g_trip.cartSpots, Encounter::Spawned(), g_trip.marker);
				if (spawned > 0 && !g_trip.encounter.peaceful) Hud(g_trip.place.empty() ? std::string("Encounter on the road!") : std::format("Encounter near {}!", g_trip.place));
			}
			g_trip = Trip{};
			SetState(State::Idle);
		}

		// The map journey moved the player itself and has just closed the map.
		void SeamlessArrived(bool a_loaded)
		{
			const std::scoped_lock l{ g_lock };
			if (g_state != State::Travelling) return;
			g_trip.seamless = true;
			// The engine's travel would have passed the time; without it we do.
			if (g_trip.travelHours < 0.0f) g_trip.travelHours = g_trip.roadHours;
			Arrive("behind the map");
			// The area is there: place the enemies now, so that they are waiting when the screen clears.
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (a_loaded && player) RunArrival(player);
		}

		// ------------------------------------------------------------------ engine entry points
		// Takes the encounter off the trip: the landing is put back and the road goes on to the destination.
		void LeaveEncounter(const char* a_reason)
		{
			const auto landing = g_trip.landing;
			RestoreLanding(a_reason);
			g_trip.landing = landing;  // Save() only writes it while redirected
			g_trip.event = false;
			g_trip.encounter = {};
			g_trip.encounterId.clear();
			g_trip.cartSpots.clear();
			g_trip.world = g_trip.finalWorld;
			g_trip.expected = g_trip.finalExpected;
			g_trip.travelHours = g_trip.fullHours;
			g_trip.roadHours = g_trip.fullHours >= 0.0f ? g_trip.fullHours : g_trip.roadHoursFull;
		}

		// An event only means something with its Stop or Continue panel. Where that cannot be shown the trip
		// goes to its destination, and the event stays available.
		void DropUnaskedEvent()
		{
			const std::scoped_lock l{ g_lock };
			if (g_state == State::Travelling && g_trip.event && !g_trip.answered) LeaveEncounter("an event could not be shown");
		}

		// The answer on the journey screen. a_moveOn: run from the ambush, or pass an event by.
		MapJourney::Answer Answer(bool a_moveOn)
		{
			const std::scoped_lock l{ g_lock };
			MapJourney::Answer     answer;
			if (g_state != State::Travelling) return answer;
			g_since = Clock::now();  // the time spent deciding does not count against the trip
			g_trip.answered = true;
			if (g_trip.event) Api::Send(Api::kEventChoice, g_trip.encounterId, a_moveOn ? 0.0f : 1.0f);
			if (!a_moveOn) return answer;
			if (!g_trip.event && static_cast<int>(Rand(0.0f, 100.0f)) >= g_trip.runChance) {
				logger::info("Running away failed ({}% chance).", g_trip.runChance);
				return answer;
			}
			if (!g_trip.event) Api::Send(Api::kEncounterEscaped, g_trip.encounterId, 0.0f);
			Api::MarkDone(g_trip.encounterId);
			LeaveEncounter("the encounter was left behind");
			answer.away = true;
			const auto  landing = g_trip.landing;
			const char* refusal = landing ? Seamless::Refusal(landing.get()) : "no landing";
			if (landing && !refusal && Settings::Get().mapJourneySeamless) {
				answer.seamless = true;
				answer.landing = landing->CreateRefHandle();
			}
			return answer;
		}

		// The journey to animate on the map, if the option is on and the last evaluation found a road.
		std::optional<MapJourney::Plan> BuildJourney(RE::FormID a_marker)
		{
			const auto& settings = Settings::Get();
			// Sky Above flies the trip itself; the two animations cannot both run.
			if (!settings.mapJourney || g_skyAbove || g_shown.path.size() < 2) return std::nullopt;
			float length = 0.0f;
			for (std::size_t i = 1; i <= g_shown.stop && i < g_shown.path.size(); ++i) length += g_shown.path[i].GetDistance(g_shown.path[i - 1]);
			const float share = std::clamp((length - 20000.0f) / 280000.0f, 0.0f, 1.0f);
			g_shown.seconds = settings.mapJourneyMinSeconds + (settings.mapJourneyMaxSeconds - settings.mapJourneyMinSeconds) * share;
			g_shown.viewWidth = settings.mapJourneyViewWidth;
			g_shown.zoom = settings.mapJourneyZoom;
			const bool  armed = g_state == State::Travelling && g_trip.marker == a_marker;
			// A destination that is itself a map marker has just been moved: its icon stays where it was.
			if (armed && g_trip.redirected && g_trip.landing) {
				g_shown.movedRef = g_trip.landing->GetFormID();
				g_shown.movedPos = g_trip.originalPos;
				g_shown.movedWorld = g_trip.originalWorld;
			}
			if (armed && g_shown.encounter) {
				g_shown.choice = g_trip.event || settings.ambushChoice;
				g_shown.event = g_trip.event;
				g_shown.canRun = g_announce.canRun;
				g_shown.title = g_announce.title;
				g_shown.body = g_announce.text;
				g_shown.stopLabel = g_announce.stopLabel;
				g_shown.continueLabel = g_announce.continueLabel;
				g_shown.answer = Answer;
			}
			if (settings.simulateTime && armed) {
				auto* calendar = RE::Calendar::GetSingleton();
				g_shown.startHour = calendar ? calendar->GetHour() : 12.0f;
				g_shown.hours = g_trip.travelHours;
				g_shown.fullHours = g_trip.fullHours;
			}
			const char* refusal = !armed                            ? nullptr :
			                      !settings.mapJourneySeamless      ? "switched off (bMapJourneyNoLoadingScreen)" :
			                                                          Seamless::Refusal(g_trip.landing.get());
			if (refusal) logger::info("This trip uses the loading screen: {}.", refusal);
			if (armed && !refusal) {
				g_trip.roadHours = length / std::max(1.0f, settings.unitsPerGameHour);
				float whole = length;
				for (std::size_t i = g_shown.stop + 1; i < g_shown.path.size(); ++i) whole += g_shown.path[i].GetDistance(g_shown.path[i - 1]);
				g_trip.roadHoursFull = whole / std::max(1.0f, settings.unitsPerGameHour);
				g_shown.seamless = true;
				g_shown.landing = g_trip.landing->CreateRefHandle();
				g_shown.arrived = SeamlessArrived;
			}
			return std::exchange(g_shown, {});
		}

		std::optional<MapJourney::Plan> OnMapConfirm(RE::FastTravelConfirmCallback* a_callback, std::uint8_t a_button, RE::FormID& a_destination)
		{
			constexpr std::uint8_t kYes = 1;
			if (!a_callback || a_button != kYes || !a_callback->mapMenu) return std::nullopt;
			const auto* runtime = a_callback->mapMenu->GetRuntimeData();
			if (!runtime) return std::nullopt;
			const auto marker = runtime->mapMarker.get();
			if (!marker) return std::nullopt;
			const std::scoped_lock l{ g_lock };
			g_shown = {};
			Evaluate(marker.get(), "Map travel");
			a_destination = marker->GetFormID();
			auto journey = BuildJourney(a_destination);
			if (!journey) DropUnaskedEvent();
			return journey;
		}

		// A held carriage trip that cannot go without a loading screen: let the game travel after all.
		void TravelByGame(RE::FormID a_destination)
		{
			DropUnaskedEvent();
			if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(RE::MapMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
			SKSE::GetTaskInterface()->AddTask([a_destination] {
				auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_destination);
				auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
				if (!ref || !vm) return;
				{
					const std::scoped_lock l{ g_lock };
					g_passThrough = a_destination;
				}
				RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> result;
				vm->DispatchStaticCall("Game", "FastTravel", RE::MakeFunctionArguments(static_cast<RE::TESObjectREFR*>(ref)), result);
			});
		}

		// A carriage ride shown on the map: the road is planned and rolled for, then walked. False if the map
		// journey cannot do it and the game has to.
		bool RideOnMap(RE::TESObjectREFR* a_destination, Convoy::Crew a_crew, const char* a_source)
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			g_shown = {};
			TravelPass::Begin(player);  // a hired ride takes no travel pack
			Evaluate(a_destination, a_source);

			const auto  marker = a_destination->GetFormID();
			const auto* cell = player ? player->GetParentCell() : nullptr;
			if (g_state != State::Travelling || g_trip.marker != marker) return false;
			g_trip.carriage = true;
			if (!cell || cell->IsInteriorCell()) {
				DropUnaskedEvent();
				return false;
			}
			g_trip.crew = std::move(a_crew);
			auto journey = BuildJourney(marker);
			if (!journey) {
				DropUnaskedEvent();
				return false;
			}
			journey->carriage = !g_trip.crew.items.empty();
			SKSE::GetTaskInterface()->AddTask([plan = std::move(*journey), marker] {
				MapJourney::Open(plan, [marker] { TravelByGame(marker); });
			});
			return true;
		}

		// From the scene of an ambush to where the carriage was going: the same as hiring it again from here,
		// without paying. The rest of the road is rolled for anew.
		void ContinueCarriage(RE::FormID a_destination)
		{
			auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_destination);
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!ref || !player) return;
			logger::info("Carriage: carrying on to {:08X}.", a_destination);
			{
				const std::scoped_lock l{ g_lock };
				if (g_state != State::Idle) return;
				auto crew = Convoy::Remembered();
				if (crew.items.empty()) crew = Convoy::Capture(player);  // after loading a save
				if (Settings::Get().interceptScripted) {
					if (RideOnMap(ref, std::move(crew), "Carriage carrying on")) return;
				} else {
					TravelPass::Begin(player);
					MarkDecided(ref, LandingReference(ref));
				}
			}
			TravelByGame(a_destination);
		}

		// Which scripts are behind a Game.FastTravel call. Teleport spells and powers call it too.
		struct Caller
		{
			std::string names;              // the scripts on the call stack, nearest first
			bool        spell{ false };     // one of them is a magic effect
			bool        carriage{ false };  // one of them is named like a carriage script
		};

		Caller DescribeCaller(const RE::BSScript::Stack& a_stack)
		{
			Caller out;
			int    depth = 0;
			for (const auto* frame = a_stack.top ? a_stack.top->previousFrame : nullptr; frame && depth < 16; frame = frame->previousFrame, ++depth) {
				const auto* type = frame->owningObjectType.get();
				if (!type) continue;
				std::string name = type->GetName() ? type->GetName() : "";
				if (!out.names.empty()) out.names += " < ";
				out.names += name;
				for (auto& c : name) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
				if (name.find("carriage") != std::string::npos) out.carriage = true;
				for (int i = 0; type && i < 16; ++i, type = type->GetParent()) {
					if (type->GetName() && _stricmp(type->GetName(), "ActiveMagicEffect") == 0) out.spell = true;
				}
			}
			return out;
		}

		// True if the script's call is to be swallowed: the map journey does the travelling.
		bool OnScriptTravel(RE::TESObjectREFR* a_destination, const Caller& a_caller)
		{
			const std::scoped_lock l{ g_lock };
			if (Settings::Get().trace) logger::info("Game.FastTravel({:08X})", a_destination ? a_destination->GetFormID() : 0);
			if (!a_destination) return false;
			if (g_passThrough == a_destination->GetFormID()) {
				g_passThrough = 0;
				return false;
			}
			if (!Settings::Get().interceptScripted) {
				// Switched off: the position-event fallback must leave this trip alone too.
				MarkDecided(a_destination, LandingReference(a_destination));
				return false;
			}
			g_shown = {};
			// Only a carriage ride travels the road. A teleport keeps the game's own loading screen. Seen
			// now, while the player still stands where the trip was started.
			auto*      player = RE::PlayerCharacter::GetSingleton();
			auto       crew = Convoy::Capture(player);
			const bool horseAndCart = std::ranges::any_of(crew.items, [](const Convoy::Item& i) { return i.kind == Convoy::Item::Kind::kHorse; });
			if (a_caller.spell || (!horseAndCart && !a_caller.carriage)) {
				logger::info("Script travel to {:08X} left alone: {} (scripts: {}).", a_destination->GetFormID(),
					a_caller.spell ? "cast by a spell or power" : "no carriage here", a_caller.names.empty() ? "none" : a_caller.names);
				// The position-event fallback must leave this trip alone too.
				MarkDecided(a_destination, LandingReference(a_destination));
				return false;
			}
			logger::info("Carriage travel (scripts: {}).", a_caller.names.empty() ? "none" : a_caller.names);
			return RideOnMap(a_destination, std::move(crew), "Carriage / script travel");
		}

		void OnPositionEvent(RE::PositionPlayerEvent::EVENT_TYPE a_type)
		{
			using Type = RE::PositionPlayerEvent::EVENT_TYPE;
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!player) return;
			const std::scoped_lock l{ g_lock };
			if (a_type == Type::kPre) {
				const auto& target = player->GetPlayerRuntimeData().queuedTargetLoc;
				const auto  marker = target.fastTravelMarker ? RE::TESObjectREFR::LookupByHandle(target.fastTravelMarker) : RE::NiPointer<RE::TESObjectREFR>{};
				if (Settings::Get().trace) {
					logger::info("PositionPlayer: valid={} marker={:08X} world={:08X} interior={:08X} pos=({:.0f}, {:.0f}, {:.0f})", target.isValid,
						marker ? marker->GetFormID() : 0, target.world ? target.world->GetFormID() : 0, target.interior ? target.interior->GetFormID() : 0,
						target.location.x, target.location.y, target.location.z);
				}
				// Only marker travel is fast travel; MoveTo and door transitions carry no marker.
				if (!target.isValid || target.interior || target.arrivalFunc || !marker) return;
				// A trip armed by the confirmation or the script hook must not be rolled again (or undone) here.
				if (g_state != State::Idle || AlreadyDecided(marker->GetFormID())) return;
				Evaluate(marker.get(), "Travel");
				DropUnaskedEvent();
			} else if (g_state == State::Travelling && (a_type == Type::kPost || a_type == Type::kFinish)) {
				if (IsAt(player, Tolerance())) Arrive("position event");
				else if (a_type == Type::kFinish && !InFlight(player)) Miss();
			}
		}

		void OnFrame(RE::PlayerCharacter* a_player)
		{
			if (!a_player || !a_player->Is3DLoaded()) return;
			const std::scoped_lock l{ g_lock };
			Encounter::Tick(a_player);
			Convoy::Tick(a_player);
			TravelPass::Tick(a_player);
			MapJourney::Poll();
			CheckGroundAgain(a_player);

			auto*       ui = RE::UI::GetSingleton();
			const bool  loading = ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME);
			const auto* cell = a_player->GetParentCell();
			// Something else closed the map before the marker arrived: that trip is not happening.
			if (MapJourney::Walking() && ui && !ui->IsMenuOpen(RE::MapMenu::MENU_NAME) && !MapJourney::Interrupted()) {
				MapJourney::Discard();
				Cancel("the map was closed during the travel animation");
			}
			// While the journey runs the player may already be at the destination; the arrival waits for it.
			if (MapJourney::Active()) return;
			if (g_state == State::Idle && !loading && cell && !cell->IsInteriorCell()) {
				if (auto* world = a_player->GetWorldspace()) {
					g_lastExteriorWorld = world->GetFormID();
					g_lastExteriorPos = a_player->GetPosition();
					g_lastOutdoor[RootWorld(world)->GetFormID()] = g_lastExteriorPos;
				}
			}
			const auto age = Clock::now() - g_since;
			if (g_state == State::Travelling) {
				// Fallback for travel that reports neither a position event nor the fast-travel end event.
				if (!loading && IsAt(a_player, Tolerance()) && Dist2D(a_player->GetPosition(), g_trip.origin) > 2000.0f) Arrive("position check");
				else if (age > 600s || (age > 180s && !InFlight(a_player))) Cancel("timed out");
			} else if (g_state == State::Arrived) {
				const bool ready = !loading && cell && cell->IsAttached();
				const bool flying = ready && InFlight(a_player);
				if (flying && !g_trip.sawFlight) {
					g_trip.sawFlight = true;
					logger::info("Waiting for the travel camera to land.");
				}
				if (!ready || flying) g_settledSince = Clock::now();
				// After 90 s something else is holding the camera or the controls; do not wait forever.
				if (ready && (Clock::now() - g_settledSince >= 700ms || age > 90s)) RunArrival(a_player);
				else if (age > 180s) Cancel("the arrival area never finished loading");
			}
		}

		// ------------------------------------------------------------------ hooks
		struct ConfirmHook
		{
			static void thunk(RE::FastTravelConfirmCallback* a_this, std::uint8_t a_button)
			{
				try {
					if (MapJourney::Active()) return;
					RE::FormID destination = 0;
					if (auto journey = OnMapConfirm(a_this, a_button, destination)) {
						// The map is opened anew for the walk; the confirmation is dropped, and should the
						// journey not be possible the game is asked to travel there.
						MapJourney::Open(std::move(*journey), [destination] { TravelByGame(destination); });
						return;
					}
				} catch (const std::exception& e) {
					logger::error("Map travel hook: {}", e.what());
				}
				func(a_this, a_button);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};

		// Game.FastTravel is wrapped in its slot rather than patched in its vtable. Travel mods such as
		// Sky Above put their own function object into that slot, and such an object has none of the
		// native function's vtable entries. Wrappers nest safely; the last one installed runs first.
		class TravelWrapper final : public RE::BSScript::IFunction
		{
		public:
			explicit TravelWrapper(RE::BSTSmartPointer<RE::BSScript::IFunction> a_next) :
				next(std::move(a_next)),
				// A native that does nothing, used to end the script's call when the map journey takes over.
				nothing(new RE::NativeFunction<void(RE::StaticFunctionTag*, RE::TESObjectREFR*)>("FastTravel", "Game", Nothing)) {}

			const RE::BSFixedString& GetName() const override { return next->GetName(); }
			const RE::BSFixedString& GetObjectTypeName() const override { return next->GetObjectTypeName(); }
			const RE::BSFixedString& GetStateName() const override { return next->GetStateName(); }
			RE::BSScript::TypeInfo   GetReturnType() const override { return next->GetReturnType(); }
			std::uint32_t            GetParamCount() const override { return next->GetParamCount(); }
			void GetParam(std::uint32_t a_index, RE::BSFixedString& a_name, RE::BSScript::TypeInfo& a_type) const override { next->GetParam(a_index, a_name, a_type); }
			std::uint32_t            GetStackFrameSize() const override { return next->GetStackFrameSize(); }
			bool                     GetIsNative() const override { return next->GetIsNative(); }
			bool                     GetIsStatic() const override { return next->GetIsStatic(); }
			bool                     GetIsEmpty() const override { return next->GetIsEmpty(); }
			FunctionType             GetFunctionType() const override { return next->GetFunctionType(); }
			std::uint32_t            GetUserFlags() const override { return next->GetUserFlags(); }
			const RE::BSFixedString& GetDocString() const override { return next->GetDocString(); }
			void                     InsertLocals(RE::BSScript::StackFrame* a_frame) override { next->InsertLocals(a_frame); }
			const RE::BSFixedString& GetSourceFilename() const override { return next->GetSourceFilename(); }
			bool TranslateIPToLineNumber(std::uint32_t a_ip, std::uint32_t& a_line) const override { return next->TranslateIPToLineNumber(a_ip, a_line); }
			bool GetVarNameForStackIndex(std::uint32_t a_index, RE::BSFixedString& a_name) const override { return next->GetVarNameForStackIndex(a_index, a_name); }
			bool CanBeCalledFromTasklets() const override { return next->CanBeCalledFromTasklets(); }
			void SetCallableFromTasklets(bool a_callable) override { next->SetCallableFromTasklets(a_callable); }

			CallResult Call(const RE::BSTSmartPointer<RE::BSScript::Stack>& a_stack, RE::BSScript::ErrorLogger* a_logger,
				RE::BSScript::Internal::VirtualMachine* a_vm, bool a_fromTasklets) override
			{
				try {
					if (a_stack && a_stack->top) {
						auto* frame = a_stack->top;
						auto& argument = a_stack->GetStackFrameVariable(frame, 0, a_stack->GetPageForFrame(frame));
						if (OnScriptTravel(argument.Unpack<RE::TESObjectREFR*>(), DescribeCaller(*a_stack))) return nothing->Call(a_stack, a_logger, a_vm, a_fromTasklets);
					}
				} catch (const std::exception& e) {
					logger::error("Game.FastTravel: {}", e.what());
				}
				return next->Call(a_stack, a_logger, a_vm, a_fromTasklets);
			}

		private:
			static void Nothing(RE::StaticFunctionTag*, RE::TESObjectREFR*) {}

			RE::BSTSmartPointer<RE::BSScript::IFunction> next;
			RE::BSTSmartPointer<RE::BSScript::IFunction> nothing;
		};

		// Safe to call again: it only wraps when the slot no longer holds our own wrapper.
		void InstallScriptHook()
		{
			static const RE::BSScript::IFunction* wrapper = nullptr;
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> game;
			if (!vm || !vm->GetScriptObjectType("Game", game) || !game) return;
			const RE::BSFixedString name{ "FastTravel" };
			auto* functions = game->GetGlobalFuncIter();
			for (std::uint32_t i = 0; functions && i < game->GetNumGlobalFuncs(); ++i) {
				auto& slot = functions[i].func;
				if (!slot || slot->GetName() != name || slot->GetParamCount() != 1) continue;
				if (slot.get() != wrapper) {
					auto* ours = new TravelWrapper(slot);
					slot = RE::BSTSmartPointer<RE::BSScript::IFunction>(ours);
					wrapper = ours;
					logger::info("Wrapped Game.FastTravel (carriages and script travel).");
				}
				g_scriptHook = true;
				return;
			}
		}

		void InstallConfirmHook()
		{
			static bool done = false;
			if (done) return;
			done = true;
			REL::Relocation<std::uintptr_t> confirm{ RE::FastTravelConfirmCallback::VTABLE[0] };
			ConfirmHook::func = confirm.write_vfunc(0x1, ConfirmHook::thunk);
			g_skyAbove = REX::W32::GetModuleHandleA("SeamlessFastTravel.dll") != nullptr;
			logger::info("Hooked map travel confirmation{}.", g_skyAbove ? " (Sky Above is installed)" : "");
		}

		// The last hook installed runs first, and travel mods install theirs while the data loads. These
		// are installed just after that, so the destination is decided before such a mod reads it.
		void InstallTravelHooks()
		{
			InstallConfirmHook();
			InstallScriptHook();
			MapJourney::Install();
			Convoy::Install(ContinueCarriage);
			Seamless::Install();
		}

		class PositionSink final : public RE::BSTEventSink<RE::PositionPlayerEvent>
		{
		public:
			static PositionSink* GetSingleton()
			{
				static PositionSink sink;
				return std::addressof(sink);
			}
			RE::BSEventNotifyControl ProcessEvent(const RE::PositionPlayerEvent* a_event, RE::BSTEventSource<RE::PositionPlayerEvent>*) override
			{
				try {
					if (a_event) OnPositionEvent(a_event->type.get());
				} catch (const std::exception& e) {
					logger::error("PositionPlayerEvent: {}", e.what());
				}
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		struct UpdateHook
		{
			static void thunk(RE::PlayerCharacter* a_this, float a_delta)
			{
				try {
					OnFrame(a_this);
				} catch (const std::exception& e) {
					static bool once = false;
					if (!once) {
						once = true;
						logger::error("Per-frame update: {}", e.what());
					}
				}
				func(a_this, a_delta);
			}
			static inline REL::Relocation<decltype(thunk)> func;
		};
	}

	void Install()
	{
		static bool vtables = false;
		if (!vtables) {
			REL::Relocation<std::uintptr_t> player{ RE::VTABLE_PlayerCharacter[0] };
			UpdateHook::func = player.write_vfunc(0xAD, UpdateHook::thunk);
			SKSE::GetTaskInterface()->AddTask(InstallTravelHooks);
			vtables = true;
			logger::info("Hooked player update.");
		}
		static bool sink = false;
		if (!sink) {
			if (auto* player = RE::PlayerCharacter::GetSingleton()) {
				if (auto* source = player->AsPositionPlayerEventSource()) {
					source->AddEventSink(PositionSink::GetSingleton());
					sink = true;
				}
			}
		}
	}

	void Reset()
	{
		Install();
		InstallTravelHooks();
		const std::scoped_lock l{ g_lock };
		for (const auto& moved : g_restoreAfterLoad) {
			if (auto* ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(moved.ref)) {
				Relocate(*ref, moved.world, moved.pos, moved.angle);
				logger::info("Restored a travel destination that had been saved while moved.");
			}
		}
		g_restoreAfterLoad.clear();
		Encounter::EndImmunity();
		g_redirectDisabled = false;
		g_mismatches = 0;
	}

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		const std::scoped_lock l{ g_lock };
		auto save = [&](const RE::TESObjectREFR* a_ref, const RE::NiPoint3& a_pos, const RE::NiPoint3& a_angle, RE::FormID a_world) {
			if (!g_trip.redirected || !a_ref || !a_intfc->OpenRecord(kRedirectRecord, 2)) return;
			const MovedRef moved{ a_ref->GetFormID(), a_pos, a_angle, a_world };
			a_intfc->WriteRecordData(moved);
		};
		save(g_trip.landing.get(), g_trip.originalPos, g_trip.originalAngle, g_trip.originalWorld);
		save(g_trip.alsoMoved.get(), g_trip.alsoPos, g_trip.alsoAngle, 0);
		Encounter::Save(a_intfc);
		Api::Save(a_intfc);
		Convoy::Save(a_intfc);
	}

	void Load(SKSE::SerializationInterface* a_intfc)
	{
		const std::scoped_lock l{ g_lock };
		std::uint32_t type = 0, version = 0, length = 0;
		while (a_intfc->GetNextRecordInfo(type, version, length)) {
			if (type == kRedirectRecord) {
				MovedRef moved;
				// Version 1 had no worldspace at the end.
				const std::uint32_t size = version >= 2 ? sizeof(moved) : sizeof(moved) - sizeof(moved.world);
				if (length >= size && a_intfc->ReadRecordData(&moved, size) == size) {
					if (RE::FormID world = 0; moved.world && a_intfc->ResolveFormID(moved.world, world)) moved.world = world;
					if (RE::FormID resolved = 0; a_intfc->ResolveFormID(moved.ref, resolved)) {
						moved.ref = resolved;
						g_restoreAfterLoad.push_back(moved);
					}
				}
			} else if (!Convoy::Load(a_intfc, type, length) && !Api::Load(a_intfc, type, length)) {
				Encounter::Load(a_intfc, type, length);
			}
		}
	}

	void Revert(SKSE::SerializationInterface*)
	{
		const std::scoped_lock l{ g_lock };
		MapJourney::Discard();
		Cancel("another game is being loaded");
		Encounter::Revert();
		Convoy::Revert();
		TravelPass::Revert();
		Api::Revert();
		g_passThrough = 0;
		Pool::Reset();
		g_placesBuilt = false;
		g_restoreAfterLoad.clear();
		g_decidedMarker = g_decidedLanding = 0;
		g_lastExteriorWorld = 0;
		g_lastOutdoor.clear();
	}

	void ReloadSettingsFromIni()
	{
		const std::scoped_lock l{ g_lock };
		const bool existed = Settings::LoadFromIni();
		Settings::ApplyLogLevel();
		if (!existed) Settings::Get().Save();
	}

	void ApplySettings(Settings a_new, bool a_save)
	{
		const std::scoped_lock l{ g_lock };
		Settings::Replace(std::move(a_new));
		Settings::ApplyLogLevel();
		if (a_save) Settings::Get().Save();
		logger::info("Settings applied{}.", a_save ? " and saved" : "");
	}

	void RebuildRoads()
	{
		SKSE::GetTaskInterface()->AddTask([] { Roads::Start(true); });
	}

	void OnFastTravelEnd(float a_hours)
	{
		SKSE::GetTaskInterface()->AddTask([a_hours] {
			const std::scoped_lock l{ g_lock };
			if (Settings::Get().trace) logger::info("Fast travel ended, {:.2f} game hours.", a_hours);
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (g_state == State::Travelling && player && IsAt(player, Tolerance())) Arrive("fast travel end");
			TravelPass::Tick(player);
			TravelPass::Ended();
			// The next trip to the same destination is a new decision.
			g_decidedMarker = g_decidedLanding = 0;
		});
	}

	Status GetStatus()
	{
		Status           status;
		std::scoped_lock l{ g_statusLock };
		status.lastPlan = g_lastPlan;
		status.state = g_stateText;
		status.redirectDisabled = g_redirectDisabled;
		status.scriptHook = g_scriptHook;
		status.skyAbove = g_skyAbove;
		return status;
	}
}
