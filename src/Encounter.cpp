#include "Encounter.h"

#include "Settings.h"

namespace Encounter
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		constexpr RE::FormID    kCurrentFollowerFaction = 0x0005C84E;  // Skyrim.esm
		constexpr float         kFollowerRadius = 5000.0f;
		constexpr std::uint32_t kImmunityRecord = 'IMMU';

		struct PendingCombat
		{
			RE::ObjectRefHandle handle;
			Clock::time_point   startAfter;
			Clock::time_point   expires;
		};
		std::vector<PendingCombat> g_pending;
		std::vector<RE::ObjectRefHandle> g_spawned;

		struct Protected
		{
			RE::FormID   actor{ 0 };
			std::uint8_t wasEssential{ 0 };
			std::uint8_t wasGhost{ 0 };
		};
		std::vector<Protected> g_protected;
		bool                   g_immune{ false };
		bool                   g_godWasOn{ false };
		Clock::time_point      g_immuneUntil{};

		// The flag the console command "tgm" toggles. It is written directly: asking the engine to switch god
		// mode off right before it was switched on again left it stuck on.
		bool& GodMode()
		{
			static REL::Relocation<bool*> flag{ RELOCATION_ID(517711, 404238) };
			return *flag;
		}

		// Ghosted actors cannot be hit at all. There is no native setter, so ask the Papyrus one.
		void SetGhost(RE::Actor* a_actor, bool a_ghost)
		{
			auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
			if (!vm || !a_actor) return;
			auto* policy = vm->GetObjectHandlePolicy();
			if (!policy) return;
			const auto handle = policy->GetHandleForObject(static_cast<RE::VMTypeID>(RE::Actor::FORMTYPE), a_actor);
			if (handle == policy->EmptyHandle()) return;
			auto*                                                  args = RE::MakeFunctionArguments(static_cast<bool>(a_ghost));
			RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
			vm->DispatchMethodCall(handle, "Actor", "SetGhost", args, callback);
		}

		void Release(const Protected& a_entry)
		{
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(a_entry.actor);
			if (!actor) return;
			auto& flags = actor->GetActorRuntimeData().boolFlags;
			if (!a_entry.wasEssential) flags.reset(RE::Actor::BOOL_FLAGS::kEssential);
			if (!a_entry.wasGhost) SetGhost(actor, false);
		}

		void TickCombat(RE::PlayerCharacter* a_player)
		{
			const auto now = Clock::now();
			for (auto it = g_pending.begin(); it != g_pending.end();) {
				if (now < it->startAfter) {
					++it;
					continue;
				}
				auto  ref = it->handle.get();
				auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
				if (!actor || actor->IsDeleted() || actor->IsDead() || actor->IsDisabled()) {
					it = g_pending.erase(it);
					continue;
				}
				// 3D can exist before the Havok character controller does; ordering combat earlier crashed.
				if (!actor->Is3DLoaded() || !actor->GetCharController()) {
					if (now >= it->expires) {
						logger::warn("Actor {:08X} did not finish loading; leaving its own AI in charge.", actor->GetFormID());
						it = g_pending.erase(it);
					} else {
						++it;
					}
					continue;
				}
				actor->StartCombat(a_player);
				it = g_pending.erase(it);
			}
		}
	}

	std::vector<RE::Actor*> Followers(RE::PlayerCharacter* a_player)
	{
		std::vector<RE::Actor*> out;
		auto*                   lists = RE::ProcessLists::GetSingleton();
		if (!lists || !a_player) return out;
		const auto* faction = RE::TESForm::LookupByID<RE::TESFaction>(kCurrentFollowerFaction);
		lists->ForEachHighActor([&](RE::Actor* a_actor) {
			if (a_actor && a_actor != a_player && !a_actor->IsDead() && !a_actor->IsDisabled() &&
				(a_actor->IsPlayerTeammate() || (faction && a_actor->IsInFaction(faction))) &&
				a_actor->GetPosition().GetSquaredDistance(a_player->GetPosition()) <= kFollowerRadius * kFollowerRadius) {
				out.push_back(a_actor);
			}
			return RE::BSContainer::ForEachResult::kContinue;
		});
		return out;
	}

	int Spawn(RE::PlayerCharacter* a_player, const Plan& a_plan)
	{
		auto* tes = RE::TES::GetSingleton();
		auto* data = RE::TESDataHandler::GetSingleton();
		auto* worldspace = a_player ? a_player->GetWorldspace() : nullptr;
		if (!tes || !data || !worldspace) {
			logger::error("Spawn aborted: world is not available.");
			return 0;
		}
		int spawned = 0;
		g_spawned.clear();
		for (std::size_t i = 0; i < a_plan.enemies.size() && i < a_plan.spots.size(); ++i) {
			auto* form = RE::TESForm::LookupByID(a_plan.enemies[i].base);
			auto* base = form ? form->As<RE::TESBoundObject>() : nullptr;
			if (!base) continue;
			RE::NiPoint3 pos{ a_plan.spots[i].x, a_plan.spots[i].y, a_plan.spots[i].z + 16.0f };
			// The navmesh height comes from the plugins; trust the loaded terrain if it is above it.
			if (float land = 0.0f; tes->GetLandHeight(pos, land) && land > pos.z - 16.0f && land - pos.z < 256.0f) pos.z = land + 16.0f;

			auto* cell = tes->GetCell(pos);
			if (!cell || !cell->IsExteriorCell() || !cell->IsAttached()) {
				logger::warn("Enemy {} skipped: the cell at ({:.0f}, {:.0f}) is not loaded.", i + 1, pos.x, pos.y);
				continue;
			}
			const float        heading = std::atan2(a_plan.faceTo_x - pos.x, a_plan.faceTo_y - pos.y);
			const RE::NiPoint3 rotation{ 0.0f, 0.0f, heading };
			// Created once, at its final place. Never create-then-delete (crashed in 0.2.6).
			auto  handle = data->CreateReferenceAtLocation(base, pos, rotation, cell, worldspace, nullptr, nullptr, RE::ObjectRefHandle{}, false, true);
			auto  ref = handle.get();
			auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
			if (!actor) {
				logger::warn("Could not create enemy from base {:08X}.", base->GetFormID());
				continue;
			}
			const auto now = Clock::now();
			g_spawned.push_back(handle);
			if (!a_plan.peaceful) g_pending.push_back({ handle, now + std::chrono::milliseconds(1200 + 250 * spawned), now + std::chrono::seconds(20) });
			++spawned;
			logger::info("Spawned '{}' ({}) level {} ref {:08X} base {:08X} at ({:.0f}, {:.0f}, {:.0f}).", actor->GetName() ? actor->GetName() : "?",
				Pool::ToString(a_plan.enemies[i].cat), actor->GetLevel(), actor->GetFormID(), base->GetFormID(), pos.x, pos.y, pos.z);
		}
		return spawned;
	}

	const std::vector<RE::ObjectRefHandle>& Spawned() { return g_spawned; }

	void BeginImmunity(RE::PlayerCharacter* a_player)
	{
		const auto& settings = Settings::Get();
		if (!a_player || !settings.invulnerable || settings.invulnerableSeconds <= 0.0f) return;
		// A running immunity is only prolonged: what was on before it must not be read again.
		if (!g_immune) {
			EndImmunity();  // anything left over from a save made during an immunity
			g_godWasOn = GodMode();
		}
		GodMode() = true;
		for (auto* actor : Followers(a_player)) {
			if (std::ranges::any_of(g_protected, [&](const Protected& e) { return e.actor == actor->GetFormID(); })) continue;
			auto&     flags = actor->GetActorRuntimeData().boolFlags;
			Protected entry;
			entry.actor = actor->GetFormID();
			entry.wasEssential = flags.any(RE::Actor::BOOL_FLAGS::kEssential);
			entry.wasGhost = actor->IsGhost();
			flags.set(RE::Actor::BOOL_FLAGS::kEssential);
			if (!entry.wasGhost) SetGhost(actor, true);
			g_protected.push_back(entry);
		}
		g_immuneUntil = Clock::now() + std::chrono::milliseconds(static_cast<int>(settings.invulnerableSeconds * 1000.0f));
		g_immune = true;
		logger::info("Immunity on for {:.1f} s (player and {} follower(s)).", settings.invulnerableSeconds, g_protected.size());
	}

	void ExtendImmunity()
	{
		if (g_immune) g_immuneUntil = std::max(g_immuneUntil, Clock::now() + std::chrono::seconds(3));
	}

	void EndImmunity()
	{
		if (!g_immune && g_protected.empty()) return;
		for (const auto& entry : g_protected) Release(entry);
		g_protected.clear();
		if (g_immune && !g_godWasOn) GodMode() = false;
		g_immune = false;
		logger::info("Immunity ended; god mode is {}.", GodMode() ? "on (it was already on before the trip)" : "off");
	}

	void Tick(RE::PlayerCharacter* a_player)
	{
		if (g_immune && Clock::now() >= g_immuneUntil) EndImmunity();
		if (!g_pending.empty()) TickCombat(a_player);
	}

	void Revert()
	{
		g_pending.clear();
		// God mode and actor flags can survive a load, so clear them here without calling into Papyrus.
		// The ghost state comes back from the save (and our co-save record covers a save made mid-immunity).
		if (g_immune && !g_godWasOn) GodMode() = false;
		for (const auto& entry : g_protected) {
			auto* actor = RE::TESForm::LookupByID<RE::Actor>(entry.actor);
			if (actor && !entry.wasEssential) actor->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kEssential);
		}
		g_protected.clear();
		g_immune = false;
	}

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		if (g_protected.empty() || !a_intfc->OpenRecord(kImmunityRecord, 1)) return;
		const auto count = static_cast<std::uint32_t>(g_protected.size());
		a_intfc->WriteRecordData(count);
		for (const auto& entry : g_protected) a_intfc->WriteRecordData(entry);
	}

	void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t a_length)
	{
		if (a_type != kImmunityRecord || a_length < sizeof(std::uint32_t)) return;
		std::uint32_t count = 0;
		a_intfc->ReadRecordData(count);
		for (std::uint32_t i = 0; i < count && i < 64; ++i) {
			Protected entry;
			if (a_intfc->ReadRecordData(entry) != sizeof(entry)) break;
			if (RE::FormID resolved = 0; a_intfc->ResolveFormID(entry.actor, resolved)) {
				entry.actor = resolved;
				g_protected.push_back(entry);  // released by the next EndImmunity (kPostLoadGame)
			}
		}
	}
}
