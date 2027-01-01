#include "Menu.h"

#include "Roads.h"
#include "Settings.h"
#include "Travel.h"

// SKSE-MCP is an optional SDK for the SKSE Menu Framework 3 integration. If the SDK is not
// present, the native plugin still builds and remains configurable through its INI file.
#if __has_include(<SKSEMCP/SKSEMenuFramework.hpp>)
#    include <SKSEMCP/SKSEMenuFramework.hpp>
#    define FTA_HAS_SKSE_MCP 1
#else
#    define FTA_HAS_SKSE_MCP 0
#endif

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif

#if FTA_HAS_SKSE_MCP
namespace Menu
{
	namespace
	{
		using ImVec4 = ImGuiMCP::ImVec4;
		constexpr const char* kSection = "Roadside Encounters";

		// The menu runs on the RENDER thread, the game logic on the MAIN thread. The menu edits a private draft;
		// "Apply" posts a copy of it to the main thread.
		Settings         g_draft;
		bool             g_draftReady = false;
		bool             g_dirty = false;
		std::string      g_status;
		std::atomic_bool g_resync{ false };
		std::array<char, 256> g_textureKeywords{};

		void Tip(const char* a_text)
		{
			if (a_text && *a_text && ImGuiMCP::IsItemHovered()) ImGuiMCP::SetTooltip("%s", a_text);
		}

		void SyncDraft()
		{
			if (!g_draftReady || g_resync.exchange(false)) {
				g_draft = Settings::Copy();
				std::snprintf(g_textureKeywords.data(), g_textureKeywords.size(), "%s", g_draft.roadTextureKeywords.c_str());
				g_draftReady = true;
				g_dirty = false;
			}
		}

		void PostApply(bool a_save)
		{
			SKSE::GetTaskInterface()->AddTask([copy = g_draft, a_save]() mutable { Travel::ApplySettings(std::move(copy), a_save); });
		}

		void Check(const char* a_label, bool* a_value, const char* a_tip)
		{
			if (ImGuiMCP::Checkbox(a_label, a_value)) g_dirty = true;
			Tip(a_tip);
		}

		void Slider(const char* a_label, float* a_value, float a_min, float a_max, const char* a_fmt, const char* a_tip)
		{
			if (ImGuiMCP::SliderFloat(a_label, a_value, a_min, a_max, a_fmt)) g_dirty = true;
			Tip(a_tip);
		}

		// Editing a difficulty number switches the preset to Custom, so the numbers are not overwritten.
		void Custom(const char* a_label, float* a_value, float a_min, float a_max, const char* a_fmt, const char* a_tip)
		{
			if (ImGuiMCP::SliderFloat(a_label, a_value, a_min, a_max, a_fmt)) {
				g_draft.preset = 4;
				g_dirty = true;
			}
			Tip(a_tip);
		}

		void Custom(const char* a_label, int* a_value, int a_min, int a_max, const char* a_tip)
		{
			if (ImGuiMCP::SliderInt(a_label, a_value, a_min, a_max)) {
				g_draft.preset = 4;
				g_dirty = true;
			}
			Tip(a_tip);
		}

		void DrawToolbar()
		{
			SyncDraft();
			if (ImGuiMCP::Button("Apply")) {
				PostApply(false);
				g_dirty = false;
				g_status = "Applied to the running game (not written to the INI yet).";
			}
			Tip("Use these settings now without writing the INI.");
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Apply & Save")) {
				PostApply(true);
				g_dirty = false;
				g_status = "Applied and saved to Data/SKSE/Plugins/RoadsideEncounters.ini.";
			}
			ImGuiMCP::SameLine();
			if (ImGuiMCP::Button("Reload INI")) {
				SKSE::GetTaskInterface()->AddTask([] {
					Travel::ReloadSettingsFromIni();
					g_resync = true;
				});
				g_status = "Reloaded from the INI.";
			}
			if (g_dirty) ImGuiMCP::TextColored({ 1.0f, 0.75f, 0.2f, 1.0f }, "Unsaved changes: press Apply or Apply & Save.");
			else ImGuiMCP::TextDisabled("No pending changes.");
			if (!g_status.empty()) ImGuiMCP::TextDisabled("%s", g_status.c_str());
			ImGuiMCP::Separator();
		}

		// ------------------------------------------------------------------- pages
		void DrawDatabase()
		{
			const auto st = Roads::GetStatus();
			ImGuiMCP::SeparatorText("Road database");
			switch (st.stage) {
			case fta::BuildStage::Ready:
				ImGuiMCP::TextColored({ 0.4f, 0.9f, 0.4f, 1.0f }, "READY: %llu cells, %llu road points", static_cast<unsigned long long>(st.cells),
					static_cast<unsigned long long>(st.roadSamples));
				break;
			case fta::BuildStage::Indexing:
				ImGuiMCP::Text("Reading plugins: %u / %u (%llu records)", st.pluginsDone, st.pluginsTotal, static_cast<unsigned long long>(st.records));
				break;
			case fta::BuildStage::Decoding:
				ImGuiMCP::Text("Reading landscape and navmesh: %llu / %llu", static_cast<unsigned long long>(st.decodeDone),
					static_cast<unsigned long long>(st.decodeTotal));
				break;
			case fta::BuildStage::Failed:
				ImGuiMCP::TextColored({ 0.9f, 0.35f, 0.35f, 1.0f }, "NOT READY: see the message below and the log.");
				break;
			default:
				ImGuiMCP::Text("Working...");
				break;
			}
			ImGuiMCP::TextWrapped("%s", st.message.c_str());
			if (ImGuiMCP::Button("Rebuild road database")) Travel::RebuildRoads();
			Tip("Reads all plugins again, ignoring the cache. Apply settings first if you changed the road options.");
			ImGuiMCP::TextDisabled("Report and map pictures: Data/SKSE/Plugins/RoadsideEncounters/ (RoadData.txt, RoadMap_*.bmp)");
		}

		void __stdcall RenderOverview()
		{
			DrawToolbar();
			auto& d = g_draft;

			ImGuiMCP::SeparatorText("Main");
			Check("Enabled", &d.enabled, "When off, fast travel is completely vanilla.");
			Check("Dry run (plan only)", &d.dryRun, "Trips stay vanilla; the plugin only reports what it would have done.");
			Check("On-screen messages", &d.notify, "");
			Check("Carriages and travel mods (Game.FastTravel)", &d.interceptScripted,
				"Also covers trips started by scripts that call Game.FastTravel, such as the carriage drivers.");

			const auto st = Travel::GetStatus();
			ImGuiMCP::SeparatorText("Last trip");
			ImGuiMCP::Text("State: %s", st.state.c_str());
			ImGuiMCP::TextWrapped("%s", st.lastPlan.c_str());
			if (st.skyAbove) ImGuiMCP::Text("Sky Above detected.");
			if (!st.scriptHook) ImGuiMCP::TextColored({ 1.0f, 0.75f, 0.2f, 1.0f }, "Game.FastTravel could not be wrapped; carriages rely on the fallback.");
			if (st.redirectDisabled) {
				ImGuiMCP::TextColored({ 0.9f, 0.35f, 0.35f, 1.0f }, "Redirecting is off until a game is loaded (see the log).");
			}

			DrawDatabase();

			ImGuiMCP::SeparatorText("Testing and troubleshooting");
			Check("Force an encounter on every eligible trip", &d.forceAmbush, "For testing. Remember to switch it off.");
			Check("Trace travel events", &d.trace, "Logs what the game does during travel.");
			Check("Detailed log", &d.debugLog, "SKSE/RoadsideEncounters.log");
		}

		void __stdcall RenderDifficulty()
		{
			DrawToolbar();
			auto& d = g_draft;

			ImGuiMCP::SeparatorText("Difficulty");
			int preset = d.preset;
			if (ImGuiMCP::Combo("Preset", &preset, "Easy\0Normal\0Hard\0Brutal\0Custom\0")) {
				d.ApplyPreset(preset);
				g_dirty = true;
			}
			Tip("A preset fills in the numbers below. Changing a number switches to Custom.");

			Custom("Chance by day (%)", &d.chanceDay, 0.0f, 100.0f, "%.0f", "");
			Custom("Chance at night (%)", &d.chanceNight, 0.0f, 100.0f, "%.0f", "");
			Custom("Fewest enemies", &d.minEnemies, 1, 12, "");
			Custom("Most enemies", &d.maxEnemies, 1, 12, "");
			if (d.maxEnemies < d.minEnemies) d.maxEnemies = d.minEnemies;
			Custom("Extra enemies at night", &d.nightExtraEnemies, 0, 6, "");
			Custom("Weakest enemy (x your level)", &d.levelMinMult, 0.25f, 2.0f, "%.2f", "Enemies with fixed levels outside this range are avoided.");
			Custom("Strongest enemy (x your level)", &d.levelMaxMult, 0.5f, 3.0f, "%.2f", "");
			if (d.levelMaxMult < d.levelMinMult) d.levelMaxMult = d.levelMinMult;
			Custom("Night level bonus", &d.nightLevelBonus, 0.0f, 1.0f, "%.2f", "Added to both level multipliers at night.");

			ImGuiMCP::SeparatorText("Trip");
			Check("Longer trips are riskier", &d.longerTripsRiskier, "Up to +50% chance on the longest roads.");
			Slider("Shortest trip that can have an encounter", &d.minTripDistance, 0.0f, 60000.0f, "%.0f", "About 70 units are one meter.");
			Slider("No encounters near cities (radius)", &d.safeZoneRadius, 0.0f, 20000.0f, "%.0f", "Towns use two thirds, villages half.");
			Slider("Night starts (hour)", &d.nightStartHour, 16.0f, 24.0f, "%.0f", "");
			Slider("Night ends (hour)", &d.nightEndHour, 0.0f, 10.0f, "%.0f", "");
		}

		void __stdcall RenderFeatures()
		{
			DrawToolbar();
			auto& d = g_draft;

			ImGuiMCP::SeparatorText("Arrival protection");
			Check("Player and followers are immune on arrival", &d.invulnerable, "God mode for you, ghost state for followers.");
			Slider("Immunity (seconds)", &d.invulnerableSeconds, 0.0f, 15.0f, "%.0f", "");

			ImGuiMCP::SeparatorText("Optional features");
			const bool skyAbove = Travel::GetStatus().skyAbove;
			ImGuiMCP::BeginDisabled(skyAbove);
			Check("Animated journey on the map", &d.mapJourney,
				"A traveller walks the road on the world map while the destination loads behind it, so there is no loading screen (there still is one when mounted or going into or out of a walled city). Press Tab, Esc, E, click, A or B to skip.");
			ImGuiMCP::BeginDisabled(!d.mapJourney);
			Check("No loading screen", &d.mapJourneySeamless,
				"Moves you behind the map while the traveller walks. Turn off if the game freezes as the journey starts.");
			Check("Fixed zoom", &d.mapJourneyZoom, "Holds the map at the zoom below. Off: the camera only follows.");
			Slider("Animation, short trips (seconds)", &d.mapJourneyMinSeconds, 2.0f, 30.0f, "%.0f", "");
			Slider("Animation, long trips (seconds)", &d.mapJourneyMaxSeconds, 2.0f, 60.0f, "%.0f", "");
			if (d.mapJourneyMaxSeconds < d.mapJourneyMinSeconds) d.mapJourneyMaxSeconds = d.mapJourneyMinSeconds;
			Slider("Zoom (distance across the screen)", &d.mapJourneyViewWidth, 55000.0f, 150000.0f, "%.0f", "Smaller values zoom in closer. The map moves faster past a close camera.");
			if (ImGuiMCP::SliderInt("Map icon size (%)", &d.mapJourneyMarkerScale, 100, 300)) g_dirty = true;
			if (ImGuiMCP::Combo("Road ahead", &d.mapJourneyPathStyle, "Line\0Dashes\0Dots\0Rings\0Gold coins\0")) g_dirty = true;
			if (ImGuiMCP::Combo("Traveller", &d.mapJourneyIcon, "Arrow\0Viking\0Helm\0")) g_dirty = true;
			Check("Hide map icons during the journey", &d.mapJourneyHideMarkers, "Only the road and the traveller are shown.");
			Check("Flat traveller marker", &d.mapJourneyFlat, "Drawn lying on the map, centred on the road. Off: the standing figures.");
			Check("Ambush: run or fight", &d.ambushChoice, "The journey stops where the ambush waits and asks.");
			if (ImGuiMCP::SliderInt("Chance to run away (%)", &d.runChance, 0, 100)) g_dirty = true;
			Check("Lit circle round the traveller", &d.uiSpotlight, "The map outside it is shaded.");
			Check("Show time passing", &d.uiClock, "Needs 'Travel takes time'.");
			float colour[3]{ static_cast<float>((d.mapJourneyPathColor >> 16) & 0xFF) / 255.0f,
				static_cast<float>((d.mapJourneyPathColor >> 8) & 0xFF) / 255.0f, static_cast<float>(d.mapJourneyPathColor & 0xFF) / 255.0f };
			if (ImGuiMCP::ColorEdit3("Road colour", colour)) {
				auto part = [](float a_value) { return static_cast<int>(std::clamp(a_value, 0.0f, 1.0f) * 255.0f + 0.5f); };
				d.mapJourneyPathColor = (part(colour[0]) << 16) | (part(colour[1]) << 8) | part(colour[2]);
				g_dirty = true;
			}
			ImGuiMCP::EndDisabled();
			ImGuiMCP::EndDisabled();
			if (skyAbove) ImGuiMCP::TextDisabled("Not available with Sky Above, which shows its own flight.");
			Check("Travel takes time (by road distance)", &d.simulateTime, "Off: the game's own travel time is left alone.");
			ImGuiMCP::BeginDisabled(!d.simulateTime);
			Slider("Distance covered per hour", &d.unitsPerGameHour, 10000.0f, 150000.0f, "%.0f", "Smaller values make trips take longer.");
			ImGuiMCP::EndDisabled();

			Check("More followers = higher chance", &d.followerScaling, "A bigger group is easier to spot.");
			ImGuiMCP::BeginDisabled(!d.followerScaling);
			Slider("Added chance per follower (%)", &d.followerBonusPercent, 0.0f, 20.0f, "%.0f", "");
			ImGuiMCP::EndDisabled();

			Check("Uncleared bandit camps near the road", &d.campsEnabled, "They raise the chance and can host the encounter.");
			ImGuiMCP::BeginDisabled(!d.campsEnabled);
			Slider("How close to the road", &d.campRadius, 1000.0f, 20000.0f, "%.0f", "");
			Slider("Added chance for a camp (%)", &d.campBonusPercent, 0.0f, 60.0f, "%.0f", "");
			Slider("Encounter happens at the camp (%)", &d.campAmbushShare, 0.0f, 100.0f, "%.0f", "");
			ImGuiMCP::EndDisabled();

			ImGuiMCP::SeparatorText("Who you can encounter");
			ImGuiMCP::TextWrapped("Taken from the hostile actors that your plugins (vanilla and mods) place around the encounter point.");
			Check("Bandits and other people", &d.allowHumans, "");
			Check("Animals", &d.allowAnimals, "");
			Check("Undead", &d.allowUndead, "More common at night.");
			Check("Daedra", &d.allowDaedra, "");
			Check("Dragons", &d.allowDragons, "Off by default.");
			Check("Other creatures", &d.allowOther, "");
			Check("Giants", &d.allowGiants, "Off: they leave travellers alone unless approached.");
			ImGuiMCP::TextDisabled("Fish, mudcrabs, horkers, mammoths, foxes and other passive wildlife never appear (sPassiveCreatures in the INI).");
			Slider("Habitat radius", &d.scanRadius, 4000.0f, 40000.0f, "%.0f", "How far around the encounter point counts as local.");

			ImGuiMCP::SeparatorText("Road detection (rebuild to apply)");
			if (ImGuiMCP::InputText("Road texture keywords", g_textureKeywords.data(), g_textureKeywords.size())) {
				d.roadTextureKeywords = g_textureKeywords.data();
				g_dirty = true;
			}
			if (ImGuiMCP::SliderInt("Minimum road texture weight (%)", &d.textureMinWeight, 1, 100)) g_dirty = true;
		}
	}

	void Register()
	{
		static bool done = false;
		if (done) return;
		// SKSE loads plugins alphabetically; the framework DLL is only guaranteed to be loaded from kPostLoad on.
		if (!SKSEMenuFramework::IsInstalled() || !GetMenuFrameworkModule()) {
			logger::info("SKSE Menu Framework not found; the in-game menu is disabled (the INI still works).");
			return;
		}
		done = true;
		SKSEMenuFramework::SetSection(kSection);
		SKSEMenuFramework::AddSectionItem("Overview", RenderOverview);
		SKSEMenuFramework::AddSectionItem("Difficulty", RenderDifficulty);
		SKSEMenuFramework::AddSectionItem("Features", RenderFeatures);
		logger::info("SKSE Menu Framework {} detected; menu pages registered.", SKSEMenuFramework::GetMenuFrameworkVersion());
	}
}
#else
namespace Menu
{
	void Register()
	{
		static bool logged = false;
		if (!logged) {
			logger::warn("SKSE-MCP SDK header was not found at compile time; SKSE Menu Framework pages are disabled. Settings remain available through RoadsideEncounters.ini.");
			logged = true;
		}
	}
}
#endif
