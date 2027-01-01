#include "Settings.h"

#include <cmath>

namespace
{
	const std::filesystem::path kIniPath{ "Data/SKSE/Plugins/RoadsideEncounters.ini" };

	std::mutex g_copyLock;  // guards Copy() against Replace()

	std::string Trim(std::string s)
	{
		auto notSpace = [](unsigned char c) { return !std::isspace(c); };
		s.erase(s.begin(), std::find_if(s.begin(), s.end(), notSpace));
		s.erase(std::find_if(s.rbegin(), s.rend(), notSpace).base(), s.end());
		return s;
	}

	std::string Lower(std::string s)
	{
		std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	std::string Join(const std::vector<std::string>& a_list)
	{
		std::string out;
		for (const auto& s : a_list) {
			if (!out.empty()) out += ", ";
			out += s;
		}
		return out;
	}

	// Minimal INI parser: [Section], key = value, comments start with ';' or '#'.
	class Ini
	{
	public:
		bool Load(const std::filesystem::path& a_path)
		{
			std::ifstream in(a_path);
			if (!in.is_open()) {
				return false;
			}
			std::string line, section;
			while (std::getline(in, line)) {
				line = Trim(line);
				if (line.empty() || line[0] == ';' || line[0] == '#') {
					continue;
				}
				if (line.front() == '[' && line.back() == ']') {
					section = Lower(Trim(line.substr(1, line.size() - 2)));
					continue;
				}
				const auto eq = line.find('=');
				if (eq == std::string::npos) {
					continue;
				}
				auto key = Lower(Trim(line.substr(0, eq)));
				auto val = Trim(line.substr(eq + 1));
				// Strip a trailing comment: a ';' at the start of the value or after whitespace.
				for (std::size_t i = 0; i < val.size(); ++i) {
					if (val[i] == ';' && (i == 0 || std::isspace(static_cast<unsigned char>(val[i - 1])))) {
						val = Trim(val.substr(0, i));
						break;
					}
				}
				_map[section + "|" + key] = val;
			}
			return true;
		}

		bool Has(const char* s, const char* k) const { return _map.contains(Lower(s) + "|" + Lower(k)); }

		std::string Str(const char* s, const char* k, std::string d) const
		{
			const auto it = _map.find(Lower(s) + "|" + Lower(k));
			return it != _map.end() ? it->second : d;
		}
		bool Bool(const char* s, const char* k, bool d) const
		{
			if (!Has(s, k)) return d;
			const auto v = Lower(Str(s, k, ""));
			return v == "1" || v == "true" || v == "yes" || v == "on";
		}
		int Int(const char* s, const char* k, int d) const
		{
			if (!Has(s, k)) return d;
			try { return std::stoi(Str(s, k, "")); } catch (...) { return d; }
		}
		float Float(const char* s, const char* k, float d) const
		{
			if (!Has(s, k)) return d;
			try { return std::stof(Str(s, k, "")); } catch (...) { return d; }
		}
		std::vector<std::string> List(const char* s, const char* k, const std::vector<std::string>& d) const
		{
			const auto it = _map.find(Lower(s) + "|" + Lower(k));
			if (it == _map.end()) {
				return d;  // key missing: keep the default
			}
			std::vector<std::string> out;
			std::string              cur;
			for (char c : it->second + ",") {
				if (c == ',') {
					if (auto t = Trim(cur); !t.empty()) {
						out.push_back(t);
					}
					cur.clear();
				} else {
					cur.push_back(c);
				}
			}
			return out;  // key present but empty: the list is intentionally empty
		}

	private:
		std::unordered_map<std::string, std::string> _map;
	};

	// Small helpers for writing the INI.
	const char* B(bool v) { return v ? "true" : "false"; }

	void Line(std::string& out, std::string_view key, const std::string& value, std::string_view comment = {})
	{
		out += std::format("{} = {}", key, value);
		if (!comment.empty()) {
			out += std::format("   ; {}", comment);
		}
		out += '\n';
	}

	std::string Num(float v) { return std::format("{}", v); }
}

Settings& Settings::Get()
{
	static Settings s;
	return s;
}

Settings Settings::Copy()
{
	std::scoped_lock l{ g_copyLock };
	return Get();
}

Settings Settings::Defaults()
{
	return Settings{};
}

void Settings::Replace(Settings a_new)
{
	std::scoped_lock l{ g_copyLock };
	Get() = std::move(a_new);
}

void Settings::ApplyPreset(int a_preset)
{
	preset = std::clamp(a_preset, 0, 4);
	switch (preset) {
	case 0:  // Easy
		chanceDay = 10.0f; chanceNight = 18.0f; minEnemies = 1; maxEnemies = 2; nightExtraEnemies = 0; levelMinMult = 0.5f; levelMaxMult = 1.0f; nightLevelBonus = 0.1f;
		break;
	case 1:  // Normal
		chanceDay = 20.0f; chanceNight = 35.0f; minEnemies = 2; maxEnemies = 3; nightExtraEnemies = 1; levelMinMult = 0.7f; levelMaxMult = 1.3f; nightLevelBonus = 0.2f;
		break;
	case 2:  // Hard
		chanceDay = 30.0f; chanceNight = 50.0f; minEnemies = 3; maxEnemies = 5; nightExtraEnemies = 1; levelMinMult = 0.9f; levelMaxMult = 1.6f; nightLevelBonus = 0.25f;
		break;
	case 3:  // Brutal
		chanceDay = 45.0f; chanceNight = 70.0f; minEnemies = 4; maxEnemies = 7; nightExtraEnemies = 2; levelMinMult = 1.1f; levelMaxMult = 2.0f; nightLevelBonus = 0.3f;
		break;
	default:  // Custom: keep the numbers as they are
		break;
	}
}

bool Settings::LoadFromIni()
{
	Settings s;  // starts from factory defaults
	Ini      ini;
	const bool existed = ini.Load(kIniPath);
	if (!existed) {
		logger::warn("INI not found ({}); using defaults and creating it.", kIniPath.string());
	}
	auto real = [&](const char* section, const char* key, float& value, float lo, float hi) {
		const float read = ini.Float(section, key, value);
		if (std::isfinite(read)) value = std::clamp(read, lo, hi);
	};
	auto whole = [&](const char* section, const char* key, int& value, int lo, int hi) {
		value = std::clamp(ini.Int(section, key, value), lo, hi);
	};
	auto flag = [&](const char* section, const char* key, bool& value) { value = ini.Bool(section, key, value); };

	flag("General", "bEnabled", s.enabled);
	flag("General", "bDryRun", s.dryRun);
	flag("General", "bNotify", s.notify);
	flag("General", "bInterceptScriptedTravel", s.interceptScripted);
	flag("General", "bForceAmbush", s.forceAmbush);
	flag("General", "bTrace", s.trace);
	flag("General", "bDebugLog", s.debugLog);

	s.preset = std::clamp(ini.Int("Difficulty", "iPreset", s.preset), 0, 4);
	s.ApplyPreset(s.preset);
	if (s.preset == 4) {  // only Custom reads the numbers; presets 0-3 define them
		real("Difficulty", "fChanceDay", s.chanceDay, 0.0f, 100.0f);
		real("Difficulty", "fChanceNight", s.chanceNight, 0.0f, 100.0f);
		whole("Difficulty", "iMinEnemies", s.minEnemies, 1, 20);
		whole("Difficulty", "iMaxEnemies", s.maxEnemies, s.minEnemies, 20);
		whole("Difficulty", "iNightExtraEnemies", s.nightExtraEnemies, 0, 10);
		real("Difficulty", "fLevelMinMult", s.levelMinMult, 0.1f, 10.0f);
		real("Difficulty", "fLevelMaxMult", s.levelMaxMult, s.levelMinMult, 10.0f);
		real("Difficulty", "fNightLevelBonus", s.nightLevelBonus, 0.0f, 3.0f);
	}
	flag("Difficulty", "bLongerTripsRiskier", s.longerTripsRiskier);
	real("Difficulty", "fNightStartHour", s.nightStartHour, 0.0f, 24.0f);
	real("Difficulty", "fNightEndHour", s.nightEndHour, 0.0f, 24.0f);

	real("Route", "fMinTripDistance", s.minTripDistance, 0.0f, 500000.0f);
	// Up to 0.2.9 this was a height above the LAND surface (220 or 280). It now sits on the navmesh.
	const float clearance = ini.Float("Route", "fLandingClearance", s.landingClearance);
	if (std::fabs(clearance - 220.0f) > 0.01f && std::fabs(clearance - 280.0f) > 0.01f) real("Route", "fLandingClearance", s.landingClearance, 0.0f, 200.0f);
	real("Route", "fAmbushMinFraction", s.ambushMinFraction, 0.0f, 0.95f);
	real("Route", "fAmbushMaxFraction", s.ambushMaxFraction, s.ambushMinFraction, 1.0f);
	real("Route", "fSafeZoneRadius", s.safeZoneRadius, 0.0f, 40000.0f);

	flag("Features", "bFollowerScaling", s.followerScaling);
	real("Features", "fFollowerBonusPercent", s.followerBonusPercent, 0.0f, 50.0f);
	flag("Features", "bCamps", s.campsEnabled);
	real("Features", "fCampRadius", s.campRadius, 500.0f, 30000.0f);
	real("Features", "fCampBonusPercent", s.campBonusPercent, 0.0f, 100.0f);
	real("Features", "fCampAmbushShare", s.campAmbushShare, 0.0f, 100.0f);
	flag("Features", "bSimulateTime", s.simulateTime);
	real("Features", "fUnitsPerGameHour", s.unitsPerGameHour, 5000.0f, 500000.0f);
	flag("Features", "bInvulnerable", s.invulnerable);
	real("Features", "fInvulnerableSeconds", s.invulnerableSeconds, 0.0f, 60.0f);
	flag("Features", "bMapJourney", s.mapJourney);
	flag("Features", "bMapJourneyNoLoadingScreen", s.mapJourneySeamless);
	flag("Features", "bMapJourneyZoom", s.mapJourneyZoom);
	flag("Features", "bMapJourneyFlatMarker", s.mapJourneyFlat);
	flag("Features", "bMapJourneyHideMarkers", s.mapJourneyHideMarkers);
	real("Features", "fMapSheetHeight", s.mapSheetHeight, 0.0f, 400000.0f);
	flag("Features", "bAmbushChoice", s.ambushChoice);
	whole("Features", "iRunChance", s.runChance, 0, 100);
	flag("Features", "bJourneySpotlight", s.uiSpotlight);
	flag("Features", "bJourneyClock", s.uiClock);
	real("Features", "fMapJourneyMinSeconds", s.mapJourneyMinSeconds, 2.0f, 60.0f);
	real("Features", "fMapJourneyMaxSeconds", s.mapJourneyMaxSeconds, s.mapJourneyMinSeconds, 60.0f);
	whole("Features", "iMapJourneyPathStyle", s.mapJourneyPathStyle, 0, 4);
	whole("Features", "iMapJourneyIcon", s.mapJourneyIcon, 0, 2);
	whole("Features", "iMapJourneyPathColor", s.mapJourneyPathColor, 0, 0xFFFFFF);
	whole("Features", "iMapJourneyMarkerScale", s.mapJourneyMarkerScale, 100, 300);
	real("Features", "fMapJourneyViewWidth", s.mapJourneyViewWidth, 55000.0f, 150000.0f);

	flag("Pool", "bAllowHumans", s.allowHumans);
	flag("Pool", "bAllowAnimals", s.allowAnimals);
	flag("Pool", "bAllowUndead", s.allowUndead);
	flag("Pool", "bAllowDaedra", s.allowDaedra);
	flag("Pool", "bAllowDragons", s.allowDragons);
	flag("Pool", "bAllowOther", s.allowOther);
	flag("Pool", "bAllowGiants", s.allowGiants);
	s.passiveCreatures = ini.List("Pool", "sPassiveCreatures", s.passiveCreatures);
	s.fastCreatures = ini.List("Pool", "sFastCreatures", s.fastCreatures);
	s.hugeCreatures = ini.List("Pool", "sHugeCreatures", s.hugeCreatures);
	real("Pool", "fScanRadius", s.scanRadius, 4000.0f, 60000.0f);
	s.fallbackPool = ini.List("Pool", "sFallbackPool", s.fallbackPool);

	// The old default lists matched ordinary ground textures; only a customised list is kept.
	const auto keywords = ini.Str("RoadDatabase", "sRoadTextureKeywords", s.roadTextureKeywords);
	if (keywords != "road,roads,path,track,trail" && keywords != "road,roads,path,track,trail,dirt02,dirtpath,grounddirt,cobble,stonepath") {
		s.roadTextureKeywords = keywords;
	}
	whole("RoadDatabase", "iRoadTextureMinWeight", s.textureMinWeight, 1, 100);
	whole("RoadDatabase", "iBuildThreads", s.buildThreads, 1, 8);

	Replace(std::move(s));
	return existed;
}

void Settings::ApplyLogLevel()
{
	const auto level = Get().debugLog ? spdlog::level::debug : spdlog::level::info;
	spdlog::default_logger()->set_level(level);
	spdlog::default_logger()->flush_on(level);
}

void Settings::Save() const
{
	std::string o;
	o += "; =====================================================================\n";
	o += ";  RoadsideEncounters.ini  ->  Data/SKSE/Plugins/RoadsideEncounters.ini\n";
	o += ";  Edit by hand, or in-game through SKSE Menu Framework\n";
	o += ";  (Mod Control Panel -> Roadside Encounters).\n";
	o += "; =====================================================================\n\n";

	o += "[General]\n";
	Line(o, "bEnabled", B(enabled), "master switch");
	Line(o, "bDryRun", B(dryRun), "only report what would happen; the travel is never changed");
	Line(o, "bNotify", B(notify), "on-screen messages");
	Line(o, "bInterceptScriptedTravel", B(interceptScripted), "carriages and travel mods that call Game.FastTravel");
	Line(o, "bForceAmbush", B(forceAmbush), "TESTING: every eligible trip has an encounter");
	Line(o, "bTrace", B(trace), "log every travel event (for diagnosing)");
	Line(o, "bDebugLog", B(debugLog), "verbose log");

	o += "\n[Difficulty]\n";
	o += "; iPreset: 0 Easy, 1 Normal, 2 Hard, 3 Brutal, 4 Custom. Presets 0-3 overwrite the numbers below.\n";
	Line(o, "iPreset", std::to_string(preset));
	Line(o, "fChanceDay", Num(chanceDay), "percent (Custom only)");
	Line(o, "fChanceNight", Num(chanceNight), "percent (Custom only)");
	Line(o, "iMinEnemies", std::to_string(minEnemies), "(Custom only)");
	Line(o, "iMaxEnemies", std::to_string(maxEnemies), "(Custom only)");
	Line(o, "iNightExtraEnemies", std::to_string(nightExtraEnemies), "(Custom only)");
	Line(o, "fLevelMinMult", Num(levelMinMult), "enemy level relative to yours (Custom only)");
	Line(o, "fLevelMaxMult", Num(levelMaxMult), "(Custom only)");
	Line(o, "fNightLevelBonus", Num(nightLevelBonus), "added to both at night (Custom only)");
	Line(o, "bLongerTripsRiskier", B(longerTripsRiskier), "up to +50% on the longest roads");
	Line(o, "fNightStartHour", Num(nightStartHour));
	Line(o, "fNightEndHour", Num(nightEndHour));

	o += "\n[Route]\n";
	Line(o, "fMinTripDistance", Num(minTripDistance), "shorter trips never have an encounter (~70 units per meter)");
	Line(o, "fLandingClearance", Num(landingClearance), "arrival height above the walkable surface");
	Line(o, "fAmbushMinFraction", Num(ambushMinFraction), "the encounter happens between these fractions of the road");
	Line(o, "fAmbushMaxFraction", Num(ambushMaxFraction));
	Line(o, "fSafeZoneRadius", Num(safeZoneRadius), "no encounter this close to a city (towns 2/3, villages 1/2)");

	o += "\n[Features]\n";
	Line(o, "bFollowerScaling", B(followerScaling), "more followers = higher chance");
	Line(o, "fFollowerBonusPercent", Num(followerBonusPercent));
	Line(o, "bCamps", B(campsEnabled), "uncleared bandit camps near the road raise the chance and can host the encounter");
	Line(o, "fCampRadius", Num(campRadius));
	Line(o, "fCampBonusPercent", Num(campBonusPercent));
	Line(o, "fCampAmbushShare", Num(campAmbushShare), "percent of camp encounters that happen next to the camp");
	Line(o, "bSimulateTime", B(simulateTime), "travel takes time according to the road distance");
	Line(o, "fUnitsPerGameHour", Num(unitsPerGameHour), "smaller = trips take longer");
	Line(o, "bInvulnerable", B(invulnerable), "player and followers are immune right after an encounter arrival");
	Line(o, "fInvulnerableSeconds", Num(invulnerableSeconds));
	Line(o, "bMapJourney", B(mapJourney), "animate the trip on the world map (not with Sky Above)");
	Line(o, "bMapJourneyNoLoadingScreen", B(mapJourneySeamless), "move behind the map; off: the game's loading screen after the animation");
	Line(o, "bMapJourneyZoom", B(mapJourneyZoom), "hold the map at fMapJourneyViewWidth; off: only pan");
	Line(o, "fMapJourneyMinSeconds", Num(mapJourneyMinSeconds), "short trips");
	Line(o, "fMapJourneyMaxSeconds", Num(mapJourneyMaxSeconds), "the longest trips");
	Line(o, "iMapJourneyPathStyle", std::to_string(mapJourneyPathStyle), "road ahead: 0 line, 1 dashes, 2 dots, 3 rings, 4 gold coins");
	Line(o, "iMapJourneyIcon", std::to_string(mapJourneyIcon), "traveller: 0 arrow, 1 viking, 2 helm");
	Line(o, "iMapJourneyPathColor", std::to_string(mapJourneyPathColor), "road colour as a number: red*65536 + green*256 + blue");
	Line(o, "iMapJourneyMarkerScale", std::to_string(mapJourneyMarkerScale), "map icons during the journey, percent");
	Line(o, "fMapJourneyViewWidth", Num(mapJourneyViewWidth), "zoom during the journey: game units across the screen, smaller is closer");
	Line(o, "bMapJourneyHideMarkers", B(mapJourneyHideMarkers), "hide the map's icons while the journey is shown");
	Line(o, "bMapJourneyFlatMarker", B(mapJourneyFlat), "the traveller lies flat on the map; off: the standing 3D figures");
	Line(o, "fMapSheetHeight", Num(mapSheetHeight), "flat paper maps: height of the sheet; 0 finds it out (see the log: Map sheet)");
	Line(o, "bAmbushChoice", B(ambushChoice), "during the journey an ambush is announced: run or fight");
	Line(o, "iRunChance", std::to_string(runChance), "chance to get away, percent; lower for fast, big or many enemies and at night");
	Line(o, "bJourneySpotlight", B(uiSpotlight), "shade the map outside a circle round the traveller");
	Line(o, "bJourneyClock", B(uiClock), "show time passing (needs bSimulateTime)");

	o += "\n[Pool]\n";
	o += "; Enemies are the hostile actors that the active plugins place around the encounter point.\n";
	Line(o, "bAllowHumans", B(allowHumans));
	Line(o, "bAllowAnimals", B(allowAnimals), "aggressive wildlife");
	Line(o, "bAllowUndead", B(allowUndead));
	Line(o, "bAllowDaedra", B(allowDaedra));
	Line(o, "bAllowDragons", B(allowDragons));
	Line(o, "bAllowOther", B(allowOther), "trolls, spriggans, modded creature types");
	Line(o, "bAllowGiants", B(allowGiants), "giants leave travellers alone unless approached");
	Line(o, "sPassiveCreatures", Join(passiveCreatures), "never spawned: words in the race or creature name");
	Line(o, "sFastCreatures", Join(fastCreatures), "harder to run from");
	Line(o, "sHugeCreatures", Join(hugeCreatures), "much harder to run from");
	Line(o, "fScanRadius", Num(scanRadius), "widened automatically when nothing lives that close");
	Line(o, "sFallbackPool", Join(fallbackPool), "Plugin.esp|0x123456 entries (NPC or leveled NPC) used when nothing else is found");

	o += "\n[RoadDatabase]\n";
	o += "; Changing these rebuilds the database (use the menu button or restart the game).\n";
	Line(o, "sRoadTextureKeywords", roadTextureKeywords, "land textures whose name contains one of these are roads");
	Line(o, "iRoadTextureMinWeight", std::to_string(textureMinWeight), "minimum texture opacity, 1-100");
	Line(o, "iBuildThreads", std::to_string(buildThreads), "1-8, used while reading plugins");

	try {
		std::ofstream out(kIniPath, std::ios::trunc);
		if (!out.is_open()) {
			logger::error("Could not write {}", kIniPath.string());
			return;
		}
		out << o;
		logger::info("Settings saved to {}", kIniPath.string());
	} catch (const std::exception& e) {
		logger::error("Saving the INI failed: {}", e.what());
	}
}
