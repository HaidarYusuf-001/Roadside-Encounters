#include "Seamless.h"

#include "Encounter.h"

#include <REX/W32/KERNEL32.h>

// The three engine patches below follow what Skyrim Souls RE (Vermunds, GPL-3.0-or-later,
// https://github.com/Vermunds/SkyrimSoulsRE) does for its unpaused map menu.

namespace Seamless
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		bool g_supported{ false };
		bool g_souls{ false };        // Skyrim Souls RE already runs the map unpaused and patched
		bool g_running{ false };      // the world is running under our map
		bool g_newCells{ false };
		bool g_unpausedByUs{ false };
		std::optional<Clock::time_point> g_standing;  // getting a seated player up before moving them

		struct Move
		{
			RE::ObjectRefHandle              landing;
			RE::NiPoint3                     target{};
			float                            gravity{ 1.0f };
			Clock::time_point                left{};
			std::vector<RE::ObjectRefHandle> followers;
			bool                             followersPlaced{ false };
		};
		std::optional<Move> g_move;

		using TerrainUpdate = void (*)(void*, std::uint64_t, std::uint64_t);
		REL::Relocation<TerrainUpdate> g_terrainUpdate;
		void (*g_mapModeRendering)(){ nullptr };

		// The terrain manager must not rebuild the landscape around the player while the map draws it.
		void TerrainThunk(void* a_manager, std::uint64_t a_2, std::uint64_t a_3)
		{
			if (!g_running) g_terrainUpdate(a_manager, a_2, a_3);
		}

		// The game stops updating the player while the map is open.
		bool UpdatePlayerThunk(RE::PlayerCharacter* a_player) { return a_player->Get3D2() != nullptr || g_running; }

		class CellSink final : public RE::BSTEventSink<RE::TESCellFullyLoadedEvent>
		{
		public:
			RE::BSEventNotifyControl ProcessEvent(const RE::TESCellFullyLoadedEvent*, RE::BSTEventSource<RE::TESCellFullyLoadedEvent>*) override
			{
				g_newCells = true;
				return RE::BSEventNotifyControl::kContinue;
			}
		};

		void Place(RE::PlayerCharacter* a_player, const RE::NiPoint3& a_pos, bool a_far)
		{
			// A long move must warp the Havok controller first, or it sweeps the whole distance and crashes.
			if (auto* controller = a_player->GetCharController(); controller && a_far) {
				const float scale = RE::bhkWorld::GetWorldScale();
				controller->SetPositionImpl(RE::hkVector4(a_pos.x * scale, a_pos.y * scale, a_pos.z * scale, 0.0f), false, true);
			}
			a_player->SetPosition(a_pos, true);
			if (auto* controller = a_player->GetCharController()) {
				controller->SetLinearVelocityImpl(RE::hkVector4(0.0f, 0.0f, 0.0f, 0.0f));
				controller->gravity = 0.0f;
				controller->fallStartHeight = a_pos.z;
				controller->fallTime = 0.0f;
			}
		}

		bool Loaded(const RE::PlayerCharacter* a_player, const RE::NiPoint3& a_target)
		{
			auto* cell = a_player->GetParentCell();
			if (!cell || !cell->IsExteriorCell() || !cell->IsAttached() || !a_player->Is3DLoaded()) return false;
			const auto* coordinates = cell->GetCoordinates();
			return coordinates && coordinates->cellX == static_cast<std::int32_t>(std::floor(a_target.x / 4096.0f)) &&
			       coordinates->cellY == static_cast<std::int32_t>(std::floor(a_target.y / 4096.0f));
		}

		void PlaceFollowers(RE::PlayerCharacter* a_player)
		{
			const float         heading = a_player->data.angle.z;
			const RE::NiPoint3  forward{ std::sin(heading), std::cos(heading), 0.0f };
			const RE::NiPoint3  right{ forward.y, -forward.x, 0.0f };
			int                 slot = 0;
			for (const auto& handle : g_move->followers) {
				const auto ref = handle.get();
				auto*      actor = ref ? ref->As<RE::Actor>() : nullptr;
				if (!actor || actor->IsDead()) continue;
				actor->MoveTo(a_player);
				const float side = (slot % 2 ? 1.0f : -1.0f) * (90.0f + 90.0f * static_cast<float>(slot / 2));
				auto        position = a_player->GetPosition() - forward * 200.0f + right * side;
				position.z += 50.0f;
				actor->SetPosition(position, true);
				(void)actor->MoveToNearestNavmesh();
				++slot;
			}
		}

		void Unpause(RE::MapMenu* a_map)
		{
			auto* ui = RE::UI::GetSingleton();
			if (ui && a_map && a_map->menuFlags.all(RE::UI_MENU_FLAGS::kPausesGame) && ui->numPausesGame > 0) {
				a_map->menuFlags.reset(RE::UI_MENU_FLAGS::kPausesGame);
				--ui->numPausesGame;
				g_unpausedByUs = true;
			}
		}

		void Repause()
		{
			auto* ui = RE::UI::GetSingleton();
			auto  map = ui ? ui->GetMenu<RE::MapMenu>() : nullptr;
			if (g_unpausedByUs && map && !map->menuFlags.all(RE::UI_MENU_FLAGS::kPausesGame)) {
				map->menuFlags.set(RE::UI_MENU_FLAGS::kPausesGame);
				++ui->numPausesGame;
			}
			g_unpausedByUs = false;
		}

		void Restore(RE::PlayerCharacter* a_player)
		{
			if (auto* controller = a_player ? a_player->GetCharController() : nullptr) {
				controller->gravity = g_move->gravity;
				controller->fallStartHeight = a_player->GetPosition().z;
				controller->fallTime = 0.0f;
			}
		}
	}

	void Install()
	{
		static bool done = false;
		if (done) return;
		done = true;

		if (auto* events = RE::ScriptEventSourceHolder::GetSingleton()) {
			static CellSink sink;
			events->AddEventSink<RE::TESCellFullyLoadedEvent>(&sink);
		}
		if (REX::W32::GetModuleHandleA("SkyrimSoulsRE.dll")) {
			g_souls = g_supported = true;
			logger::info("Skyrim Souls RE found; using its unpaused map for travel without a loading screen.");
			return;
		}
		const auto version = REL::Module::get().version();
		if (!REL::Module::IsAE() || version < REL::Version(1, 6, 1130, 0)) {
			logger::info("Travel without a loading screen needs Skyrim 1.6.1130 or newer; the loading screen stays.");
			return;
		}
		// The call moved inside this function in 1.7.
		REL::Relocation<std::uintptr_t> terrain{ REL::ID(39102), version < REL::Version(1, 7, 0, 0) ? 0x5D : 0x6E };
		REL::Relocation<std::uintptr_t> player{ REL::ID(36581), 0x7A };
		REL::Relocation<std::uintptr_t> rendering{ REL::ID(53154) };
		const auto*                     terrainBytes = reinterpret_cast<const std::uint8_t*>(terrain.address());
		const auto*                     playerBytes = reinterpret_cast<const std::uint8_t*>(player.address());
		// Only patch the instructions we expect: a relative call, and a virtual call.
		if (terrainBytes[0] != 0xE8 || playerBytes[0] != 0xFF || playerBytes[1] != 0x90) {
			logger::warn("Unexpected game code ({:02X}, {:02X} {:02X}); the loading screen stays.", terrainBytes[0], playerBytes[0], playerBytes[1]);
			return;
		}
		auto& trampoline = SKSE::GetTrampoline();
		g_terrainUpdate = trampoline.write_call<5>(terrain.address(), TerrainThunk);
		trampoline.write_call<6>(player.address(), UpdatePlayerThunk);
		g_mapModeRendering = reinterpret_cast<void (*)()>(rendering.address());
		g_supported = true;
		logger::info("Patched the game for travel without a loading screen.");
	}

	const char* Refusal(RE::TESObjectREFR* a_landing)
	{
		auto*       player = RE::PlayerCharacter::GetSingleton();
		const auto* cell = player ? player->GetParentCell() : nullptr;
		if (!g_supported) return "the game could not be patched (see the start of this log)";
		if (!a_landing || !cell) return "the destination is not known";
		if (cell->IsInteriorCell()) return "you are indoors";
		if (player->IsOnMount()) return "you are mounted";
		// Moving between worldspaces (into or out of a walled city) always takes a loading screen.
		if (!player->GetWorldspace() || player->GetWorldspace() != a_landing->GetWorldspace()) return "the destination is in another worldspace";
		return nullptr;
	}

	bool StandUp(RE::MapMenu* a_map)
	{
		auto*       player = RE::PlayerCharacter::GetSingleton();
		const auto* state = player ? player->AsActorState() : nullptr;
		if (!state || state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal) {
			if (g_standing) logger::info("The player got up after {:.1f} s.", std::chrono::duration<float>(Clock::now() - *g_standing).count());
			g_standing.reset();
			return true;
		}
		if (!g_standing) {
			// The animation only plays with the game running.
			g_standing = Clock::now();
			g_running = !g_souls;
			Unpause(a_map);
			player->NotifyAnimationGraph("IdleForceDefaultState");
			return false;
		}
		if (Clock::now() - *g_standing < std::chrono::milliseconds(2500)) return false;
		g_standing.reset();
		return true;  // still seated: Depart refuses
	}

	void Depart(RE::MapMenu* a_map, RE::ObjectRefHandle a_landing)
	{
		auto*      player = RE::PlayerCharacter::GetSingleton();
		const auto landing = a_landing.get();
		if (g_move || !player || !landing) return;
		// Moving a seated player leaves them sitting in mid air. The game's own travel handles that; we do not.
		if (const auto* state = player->AsActorState(); state && state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
			logger::warn("The player is still sitting (state {}); this trip uses the loading screen.", static_cast<int>(state->GetSitSleepState()));
			Repause();
			g_running = false;
			return;
		}
		const auto target = landing->GetPosition();
		if (!std::isfinite(target.x) || !std::isfinite(target.y) || !std::isfinite(target.z)) return;

		Move move;
		move.landing = a_landing;
		move.target = target;
		move.left = Clock::now();
		if (auto* controller = player->GetCharController()) move.gravity = controller->gravity;
		for (auto* follower : Encounter::Followers(player)) move.followers.push_back(follower->GetHandle());
		if (const auto horse = player->GetPlayerRuntimeData().lastRiddenMount.get();
			horse && !horse->IsDead() && horse->GetPosition().GetDistance(player->GetPosition()) < 4096.0f) {
			move.followers.push_back(horse->GetHandle());
		}
		g_move = std::move(move);

		g_running = !g_souls;
		Unpause(a_map);
		// Make room first: the destination is loaded next to everything that is still in memory.
		logger::info("Leaving ({:.0f}, {:.0f}); freeing the areas in memory.", player->GetPosition().x, player->GetPosition().y);
		if (auto* tes = RE::TES::GetSingleton()) tes->PurgeBufferedCells();
		logger::info("Moving the player.");
		Encounter::BeginImmunity(player);
		player->data.angle.z = landing->GetAngleZ();
		Place(player, target, true);
		logger::info("Moved to ({:.0f}, {:.0f}, {:.0f}) behind the map; waiting for the area to load.", target.x, target.y, target.z);
	}

	void Hold(RE::MapMenu* a_map)
	{
		auto* ui = RE::UI::GetSingleton();
		if (!g_move || !ui || !a_map || a_map->menuFlags.all(RE::UI_MENU_FLAGS::kPausesGame)) return;
		a_map->menuFlags.set(RE::UI_MENU_FLAGS::kPausesGame);
		++ui->numPausesGame;
		g_unpausedByUs = false;
		logger::info("The area is loaded; the world is paused until the map closes.");
	}

	void Release(RE::MapMenu* a_map)
	{
		if (g_move) Unpause(a_map);
	}

	void Tick()
	{
		if (g_newCells) {
			g_newCells = false;
			// Cells loaded under the map would otherwise show as black squares.
			if (g_running && g_mapModeRendering) {
				g_mapModeRendering();
				auto* player = RE::PlayerCharacter::GetSingleton();
				auto* world = player ? player->GetWorldspace() : nullptr;
				if (world && world->terrainManager) world->terrainManager->cachedCullState.cullTrees = false;
			}
		}
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!g_move || !player) return;
		Encounter::ExtendImmunity();
		const bool drifted = player->GetPosition().GetDistance(g_move->target) > 200.0f;
		if (drifted) Place(player, g_move->target, true);
		else if (auto* controller = player->GetCharController()) {
			controller->gravity = 0.0f;
			controller->fallTime = 0.0f;
		}
		if (!g_move->followersPlaced && Loaded(player, g_move->target)) {
			g_move->followersPlaced = true;
			PlaceFollowers(player);
		}
	}

	bool Departed() { return g_move.has_value(); }

	bool Ready() { return g_move && g_move->followersPlaced && SecondsSinceDeparture() > 1.5f; }

	float SecondsSinceDeparture() { return g_move ? std::chrono::duration<float>(Clock::now() - g_move->left).count() : 0.0f; }

	void Finish()
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (g_move && player) {
			Restore(player);
			if (!g_move->followersPlaced) {
				if (const auto landing = g_move->landing.get()) {
					logger::warn("The area did not load behind the map in time; moving there the ordinary way.");
					player->MoveTo(landing.get());
					PlaceFollowers(player);
				}
			}
		}
		g_move.reset();
		g_running = false;
	}

	// The map has to close as the pausing menu it was opened as, or the game does not bring back the sounds
	// it muted for the pause (they stayed off until another menu was opened).
	void Closing(RE::MapMenu* a_map)
	{
		if (a_map) Repause();
		g_unpausedByUs = false;
		g_standing.reset();
	}

	void Abort()
	{
		if (g_move) Restore(RE::PlayerCharacter::GetSingleton());
		Repause();
		g_move.reset();
		g_standing.reset();
		g_running = false;
	}
}
