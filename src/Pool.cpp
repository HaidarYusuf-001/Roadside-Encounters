#include "Pool.h"

#include "Planner.h"
#include "Roads.h"
#include "Settings.h"

namespace Pool
{
	namespace
	{
		constexpr RE::FormID kPlayerFaction = 0x00000DB1;  // Skyrim.esm
		// Bandits and Forsworn (and mod NPCs that join them) count as enemies even if a mod or the base data
		// expresses their hostility some other way than a faction reaction.
		constexpr std::array<RE::FormID, 2> kOutlawFactions{ 0x0001BCC0, 0x00043599 };

		struct Traits
		{
			bool                       hostile{ false };  // would attack the player on sight and may be spawned
			bool                       passive{ false };  // wildlife that must never ambush
			bool                       mixed{ false };    // a leveled list that could also resolve to passive wildlife
			Category                   cat{ Category::Other };
			std::uint16_t              level{ 0 };  // 0 = scales with the player
			std::vector<std::uint32_t> factions;
			std::string                name;
		};

		std::unordered_map<RE::FormID, Traits> g_cache;

		bool Has(const RE::TESNPC* a_npc, const RE::TESRace* a_race, const char* a_keyword)
		{
			return (a_race && a_race->HasKeywordString(a_keyword)) || (a_npc && a_npc->HasKeywordString(a_keyword));
		}

		Category Classify(RE::TESNPC* a_npc)
		{
			auto* race = a_npc ? a_npc->GetRace() : nullptr;
			if (Has(a_npc, race, "ActorTypeDragon")) return Category::Dragon;
			if (Has(a_npc, race, "ActorTypeUndead")) return Category::Undead;
			if (Has(a_npc, race, "ActorTypeDaedra")) return Category::Daedra;
			if (Has(a_npc, race, "ActorTypeAnimal")) return Category::Animal;
			if (Has(a_npc, race, "ActorTypeNPC")) return Category::Human;
			return Category::Other;
		}

		bool Allowed(Category a_cat)
		{
			const auto& s = Settings::Get();
			switch (a_cat) {
			case Category::Human: return s.allowHumans;
			case Category::Animal: return s.allowAnimals;
			case Category::Undead: return s.allowUndead;
			case Category::Daedra: return s.allowDaedra;
			case Category::Dragon: return s.allowDragons;
			default: return s.allowOther;
			}
		}

		float TimeWeight(Category a_cat, bool a_night)
		{
			if (a_night) {
				switch (a_cat) {
				case Category::Undead: return 2.0f;
				case Category::Daedra: return 1.5f;
				case Category::Animal: return 1.3f;
				case Category::Human: return 0.9f;
				default: return 1.0f;
				}
			}
			switch (a_cat) {
			case Category::Human: return 1.3f;
			case Category::Undead: return 0.4f;
			case Category::Daedra: return 0.6f;
			default: return 1.0f;
			}
		}

		bool Hates(const RE::TESFaction* a_from, const RE::TESFaction* a_to)
		{
			if (!a_from || !a_to) return false;
			// CommonLibSSE-NG 22.4.0: BSSimpleList has no usable const iterator for pointer elements.
			for (auto* reaction : const_cast<RE::TESFaction*>(a_from)->reactions) {
				if (reaction && reaction->form == a_to && reaction->fightReaction == RE::FIGHT_REACTION::kEnemy) return true;
			}
			return false;
		}

		bool EnemyOfPlayer(const RE::TESNPC* a_npc)
		{
			const auto* player = RE::TESForm::LookupByID<RE::TESFaction>(kPlayerFaction);
			for (const auto& membership : a_npc->factions) {
				const auto* faction = membership.faction;
				if (!faction || membership.rank < 0 || faction->IsVendor()) continue;
				if (std::find(kOutlawFactions.begin(), kOutlawFactions.end(), faction->GetFormID()) != kOutlawFactions.end()) return true;
				if (faction->IsPlayerEnemy() || Hates(faction, player) || Hates(player, faction)) return true;
			}
			return false;
		}

		// Fish, mudcrabs, mammoths, foxes and the like: by name, by being unable to leave the water, or by running
		// away from a fight. People, undead, daedra and dragons are never judged this way.
		bool IsPassive(const RE::TESNPC* a_npc, const RE::TESRace* a_race, Category a_cat, bool a_ownAI)
		{
			if (a_cat != Category::Animal && a_cat != Category::Other) return false;
			const auto& settings = Settings::Get();
			if (!settings.allowGiants && Has(a_npc, a_race, "ActorTypeGiant")) return true;
			if (a_ownAI && a_npc->GetConfidenceLevel() == RE::ACTOR_CONFIDENCE::kCowardly) return true;
			if (a_race) {
				using RaceFlag = RE::RACE_DATA::Flag;
				const auto& flags = a_race->data.flags;
				if (flags.any(RaceFlag::kSwims) && !flags.any(RaceFlag::kWalks) && !flags.any(RaceFlag::kFlies)) return true;
				const char* id = a_race->GetFormEditorID();
				const char* name = a_race->GetName();
				if (id && fta::NameHasWord(id, settings.passiveCreatures)) return true;
				if (name && fta::NameHasWord(name, settings.passiveCreatures)) return true;
			}
			const char* name = a_npc->GetName();
			return name && fta::NameHasWord(name, settings.passiveCreatures);
		}

		const Traits& Analyze(RE::TESForm* a_form, int a_depth);

		Traits AnalyzeList(RE::TESLevCharacter* a_list, int a_depth)
		{
			Traits out;
			const std::size_t count = std::min<std::size_t>(a_list->numEntries, 128);
			for (std::size_t i = 0; i < count && i < a_list->entries.size(); ++i) {
				const auto& child = Analyze(a_list->entries[static_cast<std::uint32_t>(i)].form, a_depth + 1);
				out.mixed = out.mixed || child.passive || child.mixed;
				out.passive = out.passive || child.passive;
				if (!child.hostile) continue;
				if (!out.hostile) {
					out.cat = child.cat;
					out.name = child.name;
					out.hostile = true;
				}
				for (const auto f : child.factions) {
					if (std::find(out.factions.begin(), out.factions.end(), f) == out.factions.end()) out.factions.push_back(f);
				}
			}
			if (out.hostile) out.passive = false;  // only "passive" when nothing in it would attack
			return out;
		}

		Traits AnalyzeNpc(RE::TESNPC* a_npc, int a_depth)
		{
			using Flag = RE::ACTOR_BASE_DATA::Flag;
			using Use = RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG;
			Traits      out;
			const auto& flags = a_npc->actorData.actorBaseFlags;
			if (a_npc->IsDeleted() || flags.any(Flag::kUnique, Flag::kEssential, Flag::kProtected, Flag::kInvulnerable)) return out;

			// Static templates are already copied into this NPC by the game. Leveled templates are resolved per
			// spawn, so the parts inherited from them have to be read from the list itself.
			Traits inherited;
			auto*  list = a_npc->baseTemplateForm ? a_npc->baseTemplateForm->As<RE::TESLevCharacter>() : nullptr;
			const auto use = a_npc->actorData.templateUseFlags;
			if (list && use.any(Use::kAIData, Use::kFactions, Use::kTraits)) inherited = AnalyzeList(list, a_depth);

			const bool fromList = list != nullptr;
			if (fromList && use.any(Use::kAIData)) {
				// AI data comes from the list: hostility is whatever its members are.
				out.hostile = inherited.hostile;
			} else {
				const auto aggression = a_npc->GetAggressionLevel();
				out.hostile = aggression == RE::ACTOR_AGGRESSION::kVeryAggressive || aggression == RE::ACTOR_AGGRESSION::kFrenzied ||
				              (aggression == RE::ACTOR_AGGRESSION::kAggressive &&
								  (fromList && use.any(Use::kFactions) ? inherited.hostile : EnemyOfPlayer(a_npc)));
			}

			if (fromList && use.any(Use::kTraits) && inherited.hostile) {
				out.cat = inherited.cat;
				out.passive = inherited.passive;
				out.mixed = inherited.mixed;
			} else {
				auto* race = a_npc->GetRace();
				if (race && race->IsChildRace()) out.hostile = false;
				out.cat = Classify(a_npc);
				out.passive = IsPassive(a_npc, race, out.cat, !(fromList && use.any(Use::kAIData)));
				if (out.passive) out.hostile = false;
			}

			if (fromList && use.any(Use::kFactions)) {
				out.factions = inherited.factions;
			} else {
				for (const auto& membership : a_npc->factions) {
					if (membership.faction && membership.rank >= 0) out.factions.push_back(membership.faction->GetFormID());
				}
			}

			if (!a_npc->HasPCLevelMult() && !(fromList && use.any(Use::kStats))) out.level = a_npc->actorData.level;
			const char* name = a_npc->GetName();
			out.name = name && *name ? name : inherited.name;
			return out;
		}

		const Traits& Analyze(RE::TESForm* a_form, int a_depth)
		{
			static const Traits none{};
			if (!a_form || a_depth > 6) return none;
			const auto id = a_form->GetFormID();
			if (const auto it = g_cache.find(id); it != g_cache.end()) return it->second;
			g_cache.emplace(id, Traits{});  // guards against template loops
			Traits result;
			if (auto* npc = a_form->As<RE::TESNPC>()) result = AnalyzeNpc(npc, a_depth);
			else if (auto* list = a_form->As<RE::TESLevCharacter>()) result = AnalyzeList(list, a_depth);
			auto& slot = g_cache[id];
			slot = std::move(result);
			return slot;
		}

		// How hard something is to run from: by the size of its race and by its name. A leveled list counts as
		// the worst it can turn into.
		fta::Threat ThreatOf(RE::TESForm* a_form, int a_depth)
		{
			fta::Threat out;
			if (!a_form || a_depth > 4) return out;
			auto merge = [&](const fta::Threat& t) {
				out.fast = out.fast || t.fast;
				out.large = out.large || t.large;
				out.huge = out.huge || t.huge;
			};
			auto* list = a_form->As<RE::TESLevCharacter>();
			if (auto* npc = a_form->As<RE::TESNPC>()) {
				list = npc->baseTemplateForm ? npc->baseTemplateForm->As<RE::TESLevCharacter>() : nullptr;
				const bool fromList = list && npc->actorData.templateUseFlags.any(RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG::kTraits);
				if (!fromList) {
					list = nullptr;
					const auto& settings = Settings::Get();
					auto*       race = npc->GetRace();
					const char* names[]{ npc->GetName(), race ? race->GetFormEditorID() : nullptr, race ? race->GetName() : nullptr };
					for (const char* name : names) {
						if (!name) continue;
						out.fast = out.fast || fta::NameHasWord(name, settings.fastCreatures);
						out.huge = out.huge || fta::NameHasWord(name, settings.hugeCreatures);
					}
					if (race) {
						const auto size = race->data.raceSize.get();
						out.large = size == RE::RACE_SIZE::kLarge;
						out.huge = out.huge || size == RE::RACE_SIZE::kExtraLarge;
					}
				}
			}
			if (list) {
				const std::size_t count = std::min<std::size_t>(list->numEntries, 32);
				for (std::size_t i = 0; i < count && i < list->entries.size(); ++i) {
					merge(ThreatOf(list->entries[static_cast<std::uint32_t>(i)].form, a_depth + 1));
				}
			}
			return out;
		}

		struct Candidate
		{
			const Traits* traits{ nullptr };
			float         weight{ 0.0f };
		};

		// The forms that may be spawned for a placed actor. A list that could turn into passive wildlife is opened
		// up, so that only its aggressive members can be chosen.
		void Spawnable(RE::TESForm* a_form, int a_depth, std::vector<RE::TESForm*>& a_out)
		{
			const auto& traits = Analyze(a_form, 0);
			if (!traits.hostile) return;
			if (!traits.mixed) {
				a_out.push_back(a_form);
				return;
			}
			auto* list = a_form->As<RE::TESLevCharacter>();
			if (auto* npc = a_form->As<RE::TESNPC>()) list = npc->baseTemplateForm ? npc->baseTemplateForm->As<RE::TESLevCharacter>() : nullptr;
			if (!list || a_depth > 6) return;
			const std::size_t count = std::min<std::size_t>(list->numEntries, 128);
			for (std::size_t i = 0; i < count && i < list->entries.size(); ++i) {
				if (auto* child = list->entries[static_cast<std::uint32_t>(i)].form) Spawnable(child, a_depth + 1, a_out);
			}
		}

		std::unordered_map<RE::FormID, Candidate> Collect(const fta::Database& a_db, const fta::World& a_world, const Request& a_request, float a_radius)
		{
			std::unordered_map<RE::FormID, Candidate> out;
			for (const auto& actor : fta::ActorsNear(a_world, a_request.center, a_radius)) {
				auto* placed = Roads::Resolve(a_db, actor.base);
				if (!placed) continue;
				std::vector<RE::TESForm*> forms;
				Spawnable(placed, 0, forms);
				const float distance = std::hypot(actor.x - a_request.center.x, actor.y - a_request.center.y);
				for (auto* form : forms) {
					const auto& traits = Analyze(form, 0);
					if (!Allowed(traits.cat)) continue;
					auto& c = out[form->GetFormID()];
					c.traits = std::addressof(traits);
					c.weight += (1.5f - std::clamp(distance / a_radius, 0.0f, 1.0f)) * TimeWeight(traits.cat, a_request.night) /
					            static_cast<float>(forms.size());
				}
			}
			return out;
		}
	}

	RE::TESForm* Lookup(const std::string& a_spec)
	{
		const auto bar = a_spec.find('|');
		if (bar == std::string::npos) return RE::TESForm::LookupByEditorID(a_spec);
		auto* data = RE::TESDataHandler::GetSingleton();
		auto  plugin = a_spec.substr(0, bar);
		while (!plugin.empty() && plugin.back() == ' ') plugin.pop_back();
		const auto local = static_cast<RE::FormID>(std::strtoul(a_spec.c_str() + bar + 1, nullptr, 16));
		return data && local ? data->LookupForm(local & 0x00FFFFFF, plugin) : nullptr;
	}

	std::optional<Member> Describe(RE::TESForm* a_form)
	{
		if (!a_form || !(a_form->Is(RE::FormType::NPC) || a_form->Is(RE::FormType::LeveledNPC))) return std::nullopt;
		const auto& traits = Analyze(a_form, 0);
		const char* own = a_form->GetName();
		std::string name = !traits.name.empty() ? traits.name : (own && *own ? std::string(own) : std::format("{:08X}", a_form->GetFormID()));
		Member      member{ a_form->GetFormID(), traits.cat, std::move(name), {} };
		member.threat = ThreatOf(a_form, 0);
		member.threat.dragon = member.cat == Category::Dragon;
		return member;
	}

	const char* ToString(Category a_cat)
	{
		switch (a_cat) {
		case Category::Human: return "human";
		case Category::Animal: return "animal";
		case Category::Undead: return "undead";
		case Category::Daedra: return "daedra";
		case Category::Dragon: return "dragon";
		default: return "other";
		}
	}

	void Reset() { g_cache.clear(); }

	std::vector<Member> Choose(const fta::Database& a_db, const fta::World& a_world, const Request& a_request, std::mt19937& a_rng)
	{
		const auto& settings = Settings::Get();
		const float night = a_request.night ? settings.nightLevelBonus : 0.0f;
		const float lo = static_cast<float>(a_request.playerLevel) * (settings.levelMinMult + night);
		const float hi = static_cast<float>(a_request.playerLevel) * (settings.levelMaxMult + night);
		auto        miss = [&](const Traits& t) {
			if (t.level == 0) return 0.0f;
			const float level = static_cast<float>(t.level);
			// A few levels of slack so that low-level characters still meet something.
			if (level >= lo - 3.0f && level <= hi + 3.0f) return 0.0f;
			return level < lo ? lo - level : level - hi;
		};

		std::vector<fta::GroupCandidate>          group;
		std::unordered_map<RE::FormID, Candidate> found;
		float                                     radius = settings.scanRadius;
		for (int step = 0; step < 3 && group.empty(); ++step, radius *= 2.0f) {
			found = Collect(a_db, a_world, a_request, radius);
			for (const auto& [id, c] : found) {
				if (miss(*c.traits) <= 0.0f) group.push_back({ id, static_cast<int>(c.traits->cat), c.weight, c.traits->factions });
			}
		}
		if (group.empty() && !found.empty()) {
			// Nobody around is in the configured level range: take whoever comes closest to it.
			float best = std::numeric_limits<float>::max();
			for (const auto& [id, c] : found) best = std::min(best, miss(*c.traits));
			for (const auto& [id, c] : found) {
				if (miss(*c.traits) <= best + 1.0f) group.push_back({ id, static_cast<int>(c.traits->cat), c.weight, c.traits->factions });
			}
		}
		if (group.empty()) {
			for (const auto& spec : settings.fallbackPool) {
				auto* form = Lookup(spec);
				if (!form || !(form->Is(RE::FormType::NPC) || form->Is(RE::FormType::LeveledNPC))) {
					logger::warn("sFallbackPool: '{}' is not a loaded NPC or leveled NPC (write it as Plugin.esp|0x123456).", spec);
					continue;
				}
				group.push_back({ form->GetFormID(), 0, 1.0f, {} });
			}
		}
		// Unordered map iteration order differs between runs; keep the draw reproducible in logs.
		std::sort(group.begin(), group.end(), [](const auto& a, const auto& b) { return a.id < b.id; });

		std::vector<Member> out;
		for (const auto id : fta::ComposeGroup(group, a_request.count, a_rng)) {
			auto* form = RE::TESForm::LookupByID(id);
			if (!form) continue;
			const auto& traits = Analyze(form, 0);
			Member member{ id, traits.cat, traits.name.empty() ? std::format("{:08X}", id) : traits.name, {} };
			member.threat = ThreatOf(form, 0);
			member.threat.dragon = traits.cat == Category::Dragon;
			out.push_back(std::move(member));
		}
		logger::info("Pool: {} candidate type(s) within {:.0f} units (level range {:.0f}-{:.0f}), {} chosen.", group.size(), radius / 2.0f, lo, hi, out.size());
		return out;
	}
}
