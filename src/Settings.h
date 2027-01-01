#pragma once

// Settings live in Data/SKSE/Plugins/RoadsideEncounters.ini and are editable in-game through SKSE Menu Framework.
//
// Threading: the live instance (Get()) is only touched on the main thread. Other threads (the menu runs on the
// render thread) read it through Copy() and change it through Travel::ApplySettings().
struct Settings
{
	// ---------------------------------------------------------------- [General]
	bool enabled{ true };
	bool dryRun{ false };              // compute and report the plan, but never change the travel
	bool notify{ true };               // on-screen messages
	bool interceptScripted{ true };    // Game.FastTravel from scripts (carriages, travel mods)
	bool forceAmbush{ false };         // testing: every eligible trip is ambushed
	bool trace{ false };
	bool debugLog{ false };

	// -------------------------------------------------------------- [Difficulty]
	int   preset{ 1 };  // 0 Easy, 1 Normal, 2 Hard, 3 Brutal, 4 Custom
	float chanceDay{ 20.0f };
	float chanceNight{ 35.0f };
	int   minEnemies{ 2 };
	int   maxEnemies{ 3 };
	int   nightExtraEnemies{ 1 };
	float levelMinMult{ 0.7f };  // enemy level relative to the player's level
	float levelMaxMult{ 1.3f };
	float nightLevelBonus{ 0.2f };  // added to both multipliers at night
	bool  longerTripsRiskier{ true };
	float nightStartHour{ 20.0f };
	float nightEndHour{ 6.0f };

	// ----------------------------------------------------------------- [Route]
	float minTripDistance{ 12000.0f };
	float landingClearance{ 24.0f };  // above the navmesh
	float ambushMinFraction{ 0.12f };
	float ambushMaxFraction{ 0.88f };
	float safeZoneRadius{ 7000.0f };  // around city markers; towns and villages use a fraction of it

	// --------------------------------------------------------------- [Features]
	bool  followerScaling{ false };
	float followerBonusPercent{ 3.0f };
	bool  campsEnabled{ false };
	float campRadius{ 6000.0f };
	float campBonusPercent{ 20.0f };
	float campAmbushShare{ 60.0f };
	bool  simulateTime{ false };
	float unitsPerGameHour{ 45000.0f };  // road distance covered in one in-game hour
	bool  invulnerable{ true };
	float invulnerableSeconds{ 5.0f };
	bool  mapJourney{ false };  // walk a marker along the road on the map before the loading screen
	bool  mapJourneySeamless{ true };    // move the player behind the map instead of a loading screen
	bool  mapJourneyZoom{ true };        // hold the map at a fixed zoom during the journey
	float mapJourneyMinSeconds{ 5.0f };
	float mapJourneyMaxSeconds{ 15.0f };
	int   mapJourneyPathStyle{ 1 };           // 0 line, 1 dashes, 2 dots, 3 rings, 4 gold coins
	int   mapJourneyIcon{ 1 };                // 0 arrow, 1 hooded traveller, 2 helm
	int   mapJourneyPathColor{ 0xF2D37A };    // RRGGBB, for every road style but the coins
	float mapJourneyViewWidth{ 70000.0f };    // zoom during the journey: game units across the screen
	int   mapJourneyMarkerScale{ 160 };       // map icons during the journey, percent
	float mapSheetHeight{ 0.0f };             // height of a flat map sheet, 0: find it out
	bool  mapJourneyHideMarkers{ false };     // no map icons during the journey
	bool  mapJourneyFlat{ true };             // the traveller lies flat on the map instead of standing on it
	bool  ambushChoice{ true };               // on the journey screen: run or fight
	int   runChance{ 70 };                    // percent, before the enemies are taken into account
	bool  uiSpotlight{ true };                // shade the map outside a circle round the traveller
	bool  uiClock{ true };                    // time passing, when travel takes time

	// -------------------------------------------------------------------- [Pool]
	bool  allowHumans{ true };
	bool  allowAnimals{ true };
	bool  allowUndead{ true };
	bool  allowDaedra{ true };
	bool  allowDragons{ false };
	bool  allowOther{ true };
	bool  allowGiants{ false };  // they leave travellers alone unless approached
	// Creatures that never ambush, matched as words in the race or creature name (modded ones too).
	std::vector<std::string> passiveCreatures{ "fish", "crab", "horker", "mammoth", "fox", "deer", "elk", "goat", "hare", "rabbit", "stag",
		"chicken", "cow", "horse", "sheep", "pig", "netch", "strider", "bird", "hawk", "butterfly", "moth", "dragonfly", "torchbug",
		"firefly", "frog", "turtle", "salmon", "whale", "seal", "walrus" };
	// Creatures that are hard to run from, matched the same way.
	std::vector<std::string> fastCreatures{ "wolf", "dog", "hound", "sabre", "sabrecat", "spider", "werewolf", "werebear", "bear", "cat", "horse" };
	std::vector<std::string> hugeCreatures{ "giant", "mammoth", "dragon" };
	float scanRadius{ 12000.0f };  // how far from the ambush point the local inhabitants are read
	std::vector<std::string> fallbackPool;

	// ----------------------------------------------------------- [Road database]
	std::string roadTextureKeywords{ "road,path,cobble,trail,wheelrut" };
	int         textureMinWeight{ 35 };
	int         buildThreads{ 2 };

	static Settings& Get();
	static Settings  Copy();
	static Settings  Defaults();
	static void      Replace(Settings a_new);
	static bool      LoadFromIni();
	static void      ApplyLogLevel();
	void             Save() const;
	void             ApplyPreset(int a_preset);
};
