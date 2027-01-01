#include "TravelPass.h"

namespace TravelPass
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		std::vector<std::pair<RE::TESBoundObject*, std::int32_t>> g_carried;
		Clock::time_point                                         g_until{};

		std::int32_t Count(RE::PlayerCharacter& a_player, const RE::TESBoundObject* a_item)
		{
			const auto held = a_player.GetInventory([a_item](RE::TESBoundObject& a_object) { return &a_object == a_item; });
			std::int32_t count = 0;
			for (const auto& [object, data] : held) count += data.first;
			return count;
		}
	}

	void Begin(RE::PlayerCharacter* a_player)
	{
		// The ride is already watched: counting again could miss a pack that has just been taken.
		if (!g_carried.empty()) {
			g_until = Clock::now() + std::chrono::minutes(3);
			return;
		}
		auto* data = RE::TESDataHandler::GetSingleton();
		// Journeyman's list of the things that count as a travel pack.
		auto* list = data ? data->LookupForm<RE::BGSListForm>(0x800, "Journeyman.esp") : nullptr;
		if (!a_player || !list) return;
		const auto held = a_player->GetInventory([list](RE::TESBoundObject& a_object) { return list->HasForm(&a_object); });
		for (const auto& [object, entry] : held) {
			if (object && entry.first > 0) g_carried.emplace_back(object, entry.first);
		}
		g_until = Clock::now() + std::chrono::minutes(3);
	}

	void Ended()
	{
		if (!g_carried.empty()) g_until = std::min(g_until, Clock::now() + std::chrono::seconds(5));
	}

	void Tick(RE::PlayerCharacter* a_player)
	{
		if (g_carried.empty() || !a_player) return;
		for (const auto& [item, count] : g_carried) {
			if (const auto missing = count - Count(*a_player, item); missing > 0) {
				a_player->AddObjectToContainer(item, nullptr, missing, nullptr);
				logger::info("Carriage: gave back {} '{}' taken during the ride.", missing, item->GetName());
			}
		}
		if (Clock::now() > g_until) g_carried.clear();
	}

	void Revert() { g_carried.clear(); }
}
