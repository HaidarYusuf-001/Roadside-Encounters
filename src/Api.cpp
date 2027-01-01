#include "Api.h"

#include "IniFile.h"

#include <set>

#include "../include/RoadsideEncountersAPI.h"

namespace Api
{
	namespace
	{
		constexpr std::uint32_t kRecord = 'PACK';
		constexpr const char*   kFolder = "Data/SKSE/Plugins/RoadsideEncounters/Encounters";

		std::mutex                     g_lock;
		std::vector<fta::PackEncounter> g_packs;
		std::set<std::string>          g_done, g_disabled, g_enabled;  // lower-case ids
		std::optional<std::string>     g_forced;
		bool                           g_safe{ false };
		std::atomic_bool               g_journey{ false };
		std::atomic_uint32_t           g_hidden{ 0 };

		const fta::PackEncounter* Find(const std::string& a_id)
		{
			const auto id = fta::IniLower(a_id);
			for (const auto& pack : g_packs) {
				if (fta::IniLower(pack.id) == id) return &pack;
			}
			return nullptr;
		}

		bool Disabled(const fta::PackEncounter& a_pack)
		{
			const auto id = fta::IniLower(a_pack.id);
			if (g_enabled.contains(id)) return false;
			return !a_pack.enabled || g_disabled.contains(id);
		}

		// ------------------------------------------------------------------ what Papyrus and C++ call
		bool SetEnabled(const std::string& a_id, bool a_enabled)
		{
			const std::scoped_lock l{ g_lock };
			if (!Find(a_id)) return false;
			const auto id = fta::IniLower(a_id);
			(a_enabled ? g_enabled : g_disabled).insert(id);
			(a_enabled ? g_disabled : g_enabled).erase(id);
			return true;
		}

		bool ForceNext(const std::string& a_id)
		{
			const std::scoped_lock l{ g_lock };
			if (!a_id.empty() && !Find(a_id)) return false;
			g_forced = a_id;
			g_safe = false;
			return true;
		}

		void NextSafe()
		{
			const std::scoped_lock l{ g_lock };
			g_safe = true;
			g_forced.reset();
		}

		bool Done(const std::string& a_id)
		{
			const std::scoped_lock l{ g_lock };
			return g_done.contains(fta::IniLower(a_id));
		}

		void ResetDone(const std::string& a_id)
		{
			const std::scoped_lock l{ g_lock };
			g_done.erase(fta::IniLower(a_id));
		}

		namespace Papyrus
		{
			using Tag = RE::StaticFunctionTag;
			std::int32_t GetVersion(Tag*) { return kVersion; }
			bool SetEncounterEnabled(Tag*, RE::BSFixedString a_id, bool a_enabled) { return SetEnabled(a_id.c_str(), a_enabled); }
			bool ForceNextEncounter(Tag*, RE::BSFixedString a_id) { return ForceNext(a_id.c_str()); }
			void SetNextTripSafe(Tag*) { NextSafe(); }
			bool IsJourneyActive(Tag*) { return g_journey; }
			bool IsEncounterDone(Tag*, RE::BSFixedString a_id) { return Done(a_id.c_str()); }
			void ResetEncounter(Tag*, RE::BSFixedString a_id) { ResetDone(a_id.c_str()); }

			bool Register(RE::BSScript::IVirtualMachine* a_vm)
			{
				constexpr auto kScript = "RoadsideEncounters";
				a_vm->RegisterFunction("GetVersion", kScript, GetVersion);
				a_vm->RegisterFunction("SetEncounterEnabled", kScript, SetEncounterEnabled);
				a_vm->RegisterFunction("ForceNextEncounter", kScript, ForceNextEncounter);
				a_vm->RegisterFunction("SetNextTripSafe", kScript, SetNextTripSafe);
				a_vm->RegisterFunction("IsJourneyActive", kScript, IsJourneyActive);
				a_vm->RegisterFunction("IsEncounterDone", kScript, IsEncounterDone);
				a_vm->RegisterFunction("ResetEncounter", kScript, ResetEncounter);
				return true;
			}
		}

		const RoadsideEncounters::Interface g_interface{
			kVersion,
			[](const char* a_id, bool a_enabled) { return SetEnabled(a_id ? a_id : "", a_enabled); },
			[](const char* a_id) { return ForceNext(a_id ? a_id : ""); },
			[]() { NextSafe(); },
			[]() { return g_journey.load(); },
			[](const char* a_id) { return Done(a_id ? a_id : ""); },
			[](const char* a_id) { ResetDone(a_id ? a_id : ""); },
			[](std::uint32_t a_parts) { g_hidden = a_parts; },
		};

		// ------------------------------------------------------------------ conditions that need the game
		// The global's editor ID is matched over the whole list: the engine's name lookup does not hold
		// globals on every setup.
		const RE::TESGlobal* Global(const std::string& a_name)
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			if (!data || a_name.empty()) return nullptr;
			for (const auto* global : data->GetFormArray<RE::TESGlobal>()) {
				const char* id = global ? global->GetFormEditorID() : nullptr;
				if (id && _stricmp(id, a_name.c_str()) == 0) return global;
			}
			return nullptr;
		}

		bool GameConditions(const fta::PackEncounter& a_pack, RE::TESWorldSpace* a_world)
		{
			if (!a_pack.worldspace.empty()) {
				const auto* form = Pool::Lookup(a_pack.worldspace);
				if (!form || form != a_world) return false;
			}
			for (const auto& condition : a_pack.globals) {
				const auto* global = Global(condition.name);
				if (!global || !fta::Compare(global->value, condition.op, condition.value)) return false;
			}
			if (!a_pack.quest.empty()) {
				auto* form = Pool::Lookup(a_pack.quest);
				auto* quest = form ? form->As<RE::TESQuest>() : nullptr;
				if (!quest) return false;
				const int stage = quest->GetCurrentStageID();
				if (a_pack.minStage >= 0 && stage < a_pack.minStage) return false;
				if (a_pack.maxStage >= 0 && stage > a_pack.maxStage) return false;
			}
			return true;
		}

		std::optional<Chosen> Build(const fta::PackEncounter& a_pack)
		{
			Chosen out{ a_pack.id, a_pack.title, a_pack.text, a_pack.stopLabel, a_pack.continueLabel, a_pack.event, a_pack.peaceful, a_pack.canRun,
				a_pack.runChance, {} };
			for (const auto& actor : a_pack.actors) {
				auto member = Pool::Describe(Pool::Lookup(actor.spec));
				if (!member) {
					logger::warn("{}: [Encounter.{}] '{}' is not a loaded NPC or leveled NPC; the encounter is skipped.", a_pack.file, a_pack.id, actor.spec);
					return std::nullopt;
				}
				for (int i = 0; i < actor.count && out.actors.size() < 16; ++i) out.actors.push_back(*member);
			}
			return out;
		}
	}

	void Install()
	{
		if (const auto* papyrus = SKSE::GetPapyrusInterface()) papyrus->Register(Papyrus::Register);
	}

	void LoadPacks()
	{
		std::vector<std::filesystem::path> files;
		std::error_code                    error;
		for (std::filesystem::directory_iterator it(kFolder, error), end; !error && it != end; it.increment(error)) {
			const auto extension = fta::IniLower(it->path().extension().string());
			if (extension == ".ini") files.push_back(it->path());
		}
		std::sort(files.begin(), files.end());
		std::vector<fta::PackEncounter> packs;
		std::vector<std::string>        problems;
		for (const auto& path : files) {
			std::ifstream file(path, std::ios::binary);
			if (!file) continue;
			const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
			for (auto& pack : fta::ParsePack(text, path.filename().string(), problems)) {
				const bool twice = std::any_of(packs.begin(), packs.end(), [&](const auto& p) { return fta::IniLower(p.id) == fta::IniLower(pack.id); });
				if (twice) problems.push_back(pack.file + ": [Encounter." + pack.id + "] is already defined; ignored");
				else packs.push_back(std::move(pack));
			}
		}
		for (const auto& problem : problems) logger::warn("Encounter files: {}", problem);
		logger::info("Encounter files: {} encounter(s) from {} file(s).", packs.size(), files.size());
		const std::scoped_lock l{ g_lock };
		g_packs = std::move(packs);
	}

	std::optional<Chosen> Choose(const fta::PackContext& a_context, RE::TESWorldSpace* a_world, bool a_hasScreen, std::mt19937& a_rng)
	{
		const std::scoped_lock l{ g_lock };
		if (g_forced && !g_forced->empty()) {
			const auto* pack = Find(*g_forced);
			if (pack && (!pack->event || a_hasScreen)) return Build(*pack);
			return std::nullopt;
		}
		if (g_forced) return std::nullopt;  // an ordinary ambush was asked for
		std::vector<const fta::PackEncounter*> fitting;
		for (const auto& pack : g_packs) {
			auto candidate = pack;
			candidate.enabled = !Disabled(pack);
			if (!fta::FitsTrip(candidate, a_context)) continue;
			if (pack.once && g_done.contains(fta::IniLower(pack.id))) continue;
			if (pack.event && !a_hasScreen) continue;
			if (!GameConditions(pack, a_world)) continue;
			fitting.push_back(&pack);
		}
		const int picked = fta::PickPack(fitting, a_rng);
		return picked < 0 ? std::nullopt : Build(*fitting[picked]);
	}

	bool Forced()
	{
		const std::scoped_lock l{ g_lock };
		return g_forced.has_value();
	}

	void ClearForced()
	{
		const std::scoped_lock l{ g_lock };
		g_forced.reset();
	}

	bool TakeSafe()
	{
		const std::scoped_lock l{ g_lock };
		return std::exchange(g_safe, false);
	}

	void MarkDone(const std::string& a_id)
	{
		if (a_id.empty()) return;
		const std::scoped_lock l{ g_lock };
		g_done.insert(fta::IniLower(a_id));
	}

	void Send(const char* a_event, const std::string& a_text, float a_number)
	{
		SKSE::GetTaskInterface()->AddTask([a_event, a_text, a_number] {
			if (auto* source = SKSE::GetModCallbackEventSource()) {
				SKSE::ModCallbackEvent event{ a_event, a_text.c_str(), a_number, nullptr };
				source->SendEvent(&event);
			}
		});
	}

	void SetJourneyActive(bool a_active)
	{
		if (g_journey.exchange(a_active) != a_active && !a_active) Send(kJourneyEnded, "", 0.0f);
	}

	std::uint32_t HiddenUi() { return g_hidden; }

	void Save(SKSE::SerializationInterface* a_intfc)
	{
		const std::scoped_lock l{ g_lock };
		if ((g_done.empty() && g_disabled.empty() && g_enabled.empty()) || !a_intfc->OpenRecord(kRecord, 1)) return;
		for (const auto* set : { &g_done, &g_disabled, &g_enabled }) {
			const auto count = static_cast<std::uint32_t>(set->size());
			a_intfc->WriteRecordData(count);
			for (const auto& id : *set) {
				const auto length = static_cast<std::uint32_t>(id.size());
				a_intfc->WriteRecordData(length);
				a_intfc->WriteRecordData(id.data(), length);
			}
		}
	}

	bool Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_type, std::uint32_t)
	{
		if (a_type != kRecord) return false;
		const std::scoped_lock l{ g_lock };
		for (auto* set : { &g_done, &g_disabled, &g_enabled }) {
			std::uint32_t count = 0;
			if (a_intfc->ReadRecordData(count) != sizeof(count) || count > 4096) return true;
			for (std::uint32_t i = 0; i < count; ++i) {
				std::uint32_t length = 0;
				if (a_intfc->ReadRecordData(length) != sizeof(length) || length > 512) return true;
				std::string id(length, '\0');
				if (a_intfc->ReadRecordData(id.data(), length) != length) return true;
				set->insert(std::move(id));
			}
		}
		return true;
	}

	void Revert()
	{
		const std::scoped_lock l{ g_lock };
		g_done.clear();
		g_disabled.clear();
		g_enabled.clear();
		g_forced.reset();
		g_safe = false;
	}
}

extern "C" __declspec(dllexport) const RoadsideEncounters::Interface* RequestRoadsideEncountersAPI(std::uint32_t a_version)
{
	return a_version >= 1 && a_version <= static_cast<std::uint32_t>(Api::kVersion) ? &Api::g_interface : nullptr;
}
