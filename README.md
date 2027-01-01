# Roadside Encounters 0.10.1

An SKSE plugin for Skyrim SE/AE: fast travel (map click or carriage) can be interrupted by enemies on the road.

**How it works**

1. You pick a destination (map or carriage).
2. **Before the loading screen**, the mod works out the route along the roads, rolls for an encounter, and picks the spot and the enemies.
3. If an encounter happens, the destination's landing point is moved to that spot for the duration of the trip. The game loads **once**.
4. After you arrive, the landing point is put back, enemies appear ahead of and behind you, and you and your followers are immune for a few seconds.

Otherwise, fast travel behaves as usual.

**Animated journey (optional, off by default).** After you confirm map travel, or hire a carriage, the map stays open (or opens), zooms in to a fixed level (`fMapJourneyViewWidth`, 55000 to 150000, whatever zoom you left the map at), and a figure facing the way it goes (eight directions) walks the road with the camera following. The road ahead is drawn and disappears as it is walked. It takes 5 to 15 seconds by default. Press Esc, Tab, E, Enter, Space, click, A or B to skip. Not available with Sky Above. Choose the look of the road (`iMapJourneyPathStyle`) and the traveller (`iMapJourneyIcon`) in the menu or the INI.

**No loading screen.** Part of the journey: the game is unpaused behind the map while the destination loads, then paused again until the map closes. If it has not loaded after 25 seconds, the game's ordinary move (with a loading screen) is used. Enemies are placed while the screen is black, then it fades in. It needs Skyrim 1.6.1130 or newer, or Skyrim Souls RE. The ordinary loading screen is still used when you are mounted, indoors, or travelling into or out of a walled city or another worldspace.

**Marker icons** are moved with the camera. Where the game's own drawing can be matched it is used; otherwise the mod's projection places them.

**Ambushed carriages.** The cart, horse, guards and the driver (not one added by a carriage mod) that stood around you are copied onto the road short of the ambush, and the guards fight. The originals stay in town. The copies cannot be hired: after the fight, activate the copied driver or horse to carry on to your destination. That is like hiring it again from where you stand, without paying: the map journey (if on), a new roll for the rest of the road, and no travel pack (Journeyman) is used up. The copies are removed once you are far away. Which objects count as the cart and crew is a guess from their models, names and plugin; the log lists what was found.

**Run or fight, and the journey screen.** On the journey an ambush is announced; choose with A/D, arrows, mouse movement or D-pad, and confirm with E, Enter, click or A. See `docs/` for the theme file and the modder API.

**0.11.0 has not been tested in game.**

The three engine patches that keep the unpaused map drawing correctly follow [Skyrim Souls RE](https://github.com/Vermunds/SkyrimSoulsRE) by Vermunds (GPL-3.0-or-later).

**Starting inside a walled city**, the route begins at that city's fast travel point (or its gate).

**With Sky Above**, the camera flies straight to the encounter point without a loading screen, and enemies appear once the camera has landed and you have control again. Trips that Sky Above does not fly (from inside a city or interior, across worldspaces, too far) still use a single loading screen. This was written against the Sky Above 1.2.0 source and has **not been tested in game**.

## What has been checked

| Checked | Not checked yet |
|---|---|
| Plugin reader, road database, cache, router, spot and enemy group selection: automated tests with mock plugin files | **Never compiled with MSVC or linked into a DLL** |
| All files type-check against the CommonLibSSE-NG v22.4.0 headers (with clang) | **Never run in game** |
| | The database has never been built from `Skyrim.esm` or a real load order |

Treat this as a test version and follow the test order below.

## Build

```powershell
.\scripts\Setup-Dependencies.ps1
xmake f -c -p windows -a x64 -m releasedbg
xmake -r
```

For the in-game menu, copy the `lib/skse-mcp` folder from your old project so that this file exists: `lib/skse-mcp/include/SKSEMCP/SKSEMenuFramework.hpp`. Without it the plugin still works, configured through the INI only.

## Install

- Copy `RoadsideEncounters.dll` and `RoadsideEncounters.ini` to `Data/SKSE/Plugins/`.
- Copy the contents of `mod/` into `Data/` (theme, example encounters, Papyrus script).
- **Remove `FastTravelAmbush.dll`** if it is installed. Both would intercept fast travel.
- The old `Data/SKSE/Plugins/FastTravelAmbush/` folder is no longer used and can be deleted. With MO2, also check the **overwrite** folder.

## Test order

Use a backup save.

1. **Database.** Start the game, wait at the main menu or load a save, then open *Roadside Encounters → Overview*. Wait for **READY**. Quit and start again: the message should say `loaded from cache`.
2. **Road map.** Open `Data/SKSE/Plugins/RoadsideEncounters/RoadData.txt` and `RoadMap_Tamriel.bmp`. Skyrim's main roads should be visibly connected.
3. **Dry run.** Turn on *Dry run* and *Force an encounter*, press **Apply**, then fast travel far. The trip stays normal; *Last trip* shows the planned spot and enemies.
4. **Map encounter.** Turn off *Dry run*. Check: one loading screen, you are on a road, enemies attack, you are briefly immune.
5. **Carriage.** Test with *Force an encounter* still on.
6. **Walled city.** From inside Whiterun or Solitude, fast travel somewhere far.
7. **Sky Above** (if you use it). Test by map and by carriage: the camera should fly to the encounter point without a loading screen, and followers should arrive there too.
8. **Optional features**, one at a time: travel time, followers, bandit camps.
9. **Animated journey** (without Sky Above). Use a backup save.
   - The zoom settles before the traveller sets off, the marker icons stay on their places, the road is drawn ahead, there is no loading screen, you stand at the destination when the map closes, followers are with you, game time has passed, and the map had no black squares or holes.
   - Set both durations to 30 seconds: nothing attacks before the map closes, and about 5 seconds after arriving `tgm` reports *God Mode Enabled* (so it was off).
   - Hire a carriage with `bForceAmbush = true`: the map opens at the carriage, and the cart and its crew are behind you on the road.
   - Also try skipping at once, and a very far trip. If something is off, turn on *Detailed log*, repeat and send the log.
10. **Turn off *Force an encounter*.**

If something goes wrong, turn on *Trace travel events* and *Detailed log*, repeat, then send `Documents/My Games/Skyrim Special Edition/SKSE/RoadsideEncounters.log` (and `SeamlessFastTravel.log` with Sky Above) together with your game version.

## Settings

| Item | Default |
|---|---|
| Difficulty | Normal: 20% chance by day, 35% at night, 2–3 enemies (+1 at night), higher levels at night |
| Short trips | no encounter below 12,000 units |
| Near cities and villages | no encounters |
| Immunity on arrival | **on**, 5 seconds (player: god mode; followers: ghost + essential) |
| Travel time simulation | off. When off, game time is left to the game or other mods |
| Followers raise the chance | off |
| Uncleared bandit camps | off |
| Dragons | off |
| Giants | off |
| Passive wildlife (fish, mudcrabs, horkers, mammoths, foxes, deer, livestock...) | never spawned |
| Animated journey on the map | off; 5 to 15 seconds, 70,000 units across the screen, dashed road, viking figurine |

## Details

- **Road** = ground textured with road/path/cobble/trail, or a navmesh triangle flagged *Preferred*. Arrival and spawn points must be on dry navmesh, so they are not inside rocks or water.
- **Database** is read directly from all active plugins without loading cells, then stored in `RoadData.bin`. It is rebuilt automatically when the load order changes.
- **Enemies** are taken from the hostile actors that plugins (vanilla and mods) place around the encounter point.
- **Passive wildlife** is filtered by the words in race and creature names (`sPassiveCreatures`, editable), by races that cannot leave the water, and by cowardly AI. A modded creature with an unusual name and aggressive AI can slip through: add a word from its name to the list. Entries in `sFallbackPool` are not filtered.
- **Carriages** are intercepted through the Papyrus function `Game.FastTravel`, with `PositionPlayerEvent` as a fallback. Teleport spells and powers use the same function and are left alone: a call counts as a carriage ride only if no magic effect script made it and a horse and cart are near you (or the calling script is named like a carriage script).

## Limitations

- If a camera mod keeps the camera far from the player on arrival, enemies appear after 90 seconds at the latest.
- Travel mods that move the player with `MoveTo` are not intercepted, except Sky Above.
- Travel between worldspaces (for example Solstheim and Skyrim), into interiors, or in worldspaces without navmesh is left unchanged.
- Enemies that only scripts create are not detected. Add them through `sFallbackPool`, which is used when no local enemy is found.
- Roads that are only meshes, with no road texture and no Preferred navmesh, are not recognised.
