## 0.11.0 — carrying on by carriage, and fixes

Not yet tested in game.

- **Carry on after an ambush** works like hiring the carriage again from where you stand: the map journey, no loading screen where possible, a new chance of an ambush, no payment.
- **Travel packs (Journeyman)** are no longer used up by carriage rides: what you carried is handed back if it is taken. Journeyman may still show its "removed" message.
- **No destination icon at the ambush:** the map marker of the destination is no longer moved (only with Sky Above).
- **Hide map icons** during the journey: `bMapJourneyHideMarkers` (off).
- **Bright map:** if the map's own weather is left on after a journey it is taken off (log: `Sky after the journey`). The cause is not confirmed.
- **Need bars removed.** The values do not change while the map is up, so the panel said nothing true about the trip. `Needs.ini` and `bJourneyNeeds` are no longer read.
- **Smaller ambush panel** (`panelScale` in Theme.ini, 0.72).

## 0.10.1 — all map icons flat on the paper

Not yet tested in game.

- On flat maps the marker icons (vanilla and modded), the road and the traveller are now drawn at the height the game itself draws icons at. It is measured while you look at the map normally (log: `Map sheet: ...`), else read from `FlatMapMarkersSSE.json`, else taken from the worldspace as before. Before, the worldspace's value (184073) was used, which did not match and made icons drift as the camera moved.
- `fMapSheetHeight` (0 = automatic) sets it by hand.

## 0.10.0 — run or fight, journey screen, modder API

Not yet tested in game.

- **Flat traveller** (`bMapJourneyFlatMarker`, on): drawn from above and centred on the road, so it no longer seems to stand above the map. Map icons are now kept on the map sheet's height in every case.
- **Journey screen:** a lit circle round the traveller; an ambush is announced with Run or Fight (`bAmbushChoice`, `iRunChance`); a clock when travel takes time; need bars for SunHelm (Survival Mode: variable names unverified). Styled by `RoadsideEncounters/Theme.ini`.
- **For modders:** encounter and event files, Papyrus functions, ModEvents, a C++ API. See `docs/`.
- New data files in `mod/`: copy its contents into `Data/`.

To check in game: panel and clock **text** appears (it uses text fields on the map movie); Run, then arriving at the real destination (map, carriage, and from a walled city); that the traveller stays on one spot of the road while the camera moves.

## 0.9.8 — freeze as the journey starts: guards, switches, more logging

Not yet tested in game. The cause of the freeze is not confirmed.

- If the map switches to the local map as the journey starts, the trip goes the ordinary way instead. The player is now moved 0.6 s after the map opens rather than 0.15 s, so this can be seen first.
- New switches: `bMapJourneyNoLoadingScreen` and `bMapJourneyZoom`.
- The log now records the steps of the move and the first frames after it.

## 0.9.7 — teleport spells are left alone

Not yet tested in game.

- Teleports such as Homeward Bound or Kyne Intervention no longer start a journey or an encounter; they use the ordinary loading screen. A script's fast travel now counts as a carriage ride only if it is not cast by a spell or power, and a horse and cart stand near you (or the script is named like a carriage script).
- A boat or other transport without a horse and cart therefore has no encounters.

## 0.9.6 — steady zoom, eight directions, carrying on after an ambush

Not yet tested in game.

- **Zoom jumping in and out (carriage), or stuck far out after zooming all the way out:** the journey no longer uses the map's zoom at all. The camera is placed directly, so the zoom you left the map at does not matter. The 0.9.4/0.9.5 change to the worldspace's camera limits is gone.
- **Zoom range:** `fMapJourneyViewWidth` is now 55000 to 150000, default 70000. An older value in your INI is raised to 55000.
- **Figures face eight directions**, so roads running north or south no longer look like sliding. The carriage's horse trots and its wheels turn; the viking is not animated.
- **Ambushed carriage:** after the fight, activate the copied driver or horse and choose Yes to carry on to your destination (with a loading screen, no second encounter). Applies to ambushes that happen from this version on.

## 0.9.5 — smoother start, cursor, bridges, new figures

Not yet tested in game.

- **Stutter as the walk started:** the player is now moved as soon as the map is up, and the walk begins only when the area has loaded. Expect a short wait on a still map.
- **Zoom still not working in 0.9.4** (the log showed the camera resting at the map's original lowest height): the limit is now lowered before the map opens. Small `fMapJourneyViewWidth` values will really be close now; on a flat paper map try 20000 to 40000 first.
- **Mouse pointer** is hidden during the journey.
- **Sinking on arched bridges and uneven ground:** the surface check now runs after every trip without a loading screen, not only ambushes, and once more shortly after.
- **Figures:** the traveller is a viking figurine with axe and shield; carriage trips show a horse, cart and driver. Neither is animated.

## 0.9.4 — real zoom, map travel icons, carriage driver

Not yet tested in game.

- **Zoom did nothing below about 150,000 units:** the worldspace limits how low the map camera goes. That limit is now lowered during the journey and put back afterwards; 0.9.3's way of moving the camera was never used by the game. `fMapJourneyViewWidth` is 500 to 60000, default 10000. A value of 500 in an existing INI is now honoured, and on a flat paper map that is very blurry.
- **Black discs on map travel:** in a map that was already open the game leaves icons undrawn. Map travel now closes the map and opens it again for the journey, as carriage trips do.
- **Carriage unusable after a trip:** the hired carriage's driver, horse and mod guards are reset after a trip without a loading screen. The cause is a guess; the carriage left at an ambush remains scenery that cannot be hired.

## 0.9.3 — seated departure, ground, sound, icons, closer zoom

Not yet tested in game.

- **Passenger visibly standing up before the map opened:** the map now opens while you are still seated; you are got up behind it, just before being moved.
- **Arriving half sunk into the ground:** once the area has loaded, the player is lifted onto the surface at the encounter point.
- **Sounds missing after travel:** the map was closed without the pause it was opened with, so the game never restored the sounds it had muted. The pause is now put back just before closing. This cause is deduced, not observed.
- **Black discs instead of icons (map travel):** icons the map had not finished drawing are now drawn by the mod. Icons are also larger (`iMapJourneyMarkerScale`, default 160).
- **Zoom stopping far out:** the game's zoom ends around 150,000 units. The camera is now moved closer directly. `fMapJourneyViewWidth` is 500 to 10000, default 4000; an older, larger value in your INI becomes 10000. The map is made to be seen from high up, so it looks coarser the closer you go.

## 0.9.2 — carriage trips and marker icons

Not yet tested in game.

- **Carriage ambush ended in a loading screen and a broken pose:** 0.9.1 moved the player onto themselves to get them off the seat, which the game carried out after the trip had started and pulled them back. That is removed. A seated player is now asked to get up before the map opens; if they are still sitting at departure, the game's own travel (with a loading screen) is used.
- **Tilted icons:** the rotation of each icon is now written; before, left-over creation data was read as an angle.
- **Plain dots and small icons:** only discovered locations and your own pin are shown (no quest markers), and icons take the size of those the game draws.

## 0.9.1 — walled cities, carriage fixes, new travellers

Not yet tested in game.

- **No encounters on trips to walled cities:** the road is now planned to the city's gate. On an ambush the landing spot is moved out onto the road, and put back on arrival.
- **Arriving seated in mid air** after a carriage trip: a seated player is stood up before being moved.
- **Carriage copies:** placed where the ground is level and nothing is in the way. They cannot be activated, and a carriage mod's driver is no longer copied.
- **Marker icons** are no longer hidden when the check against the game's drawing is inconclusive; they are then placed by the mod's own projection.
- **Traveller** turns smoothly. Goblin, wolf and fox are replaced by a hooded traveller on a stand and a spectacle helm.
- **Road colour** can be changed (`iMapJourneyPathColor`, or the colour picker in the menu).

## 0.9.0 — map journey fixes, carriages, road styles and travellers

Not yet tested in game.

- **God mode stuck on:** the arrival immunity now writes the god mode flag itself, and a running immunity is only prolonged instead of being ended and started again.
- **Attacked during the animation:** one second after the destination has loaded, the world is paused again until the map closes. Long animations are also no longer cut off after 25 seconds.
- **Zoom:** gentler, done before the traveller sets off, and not changed after that.
- **Marker icons:** placed by the mod after comparing its own projection with what the game drew. If they do not match on your map, they are hidden as before and the log says so.
- **Carriages:** the map opens and the journey starts at the carriage. On an ambush, copies of the cart, horse, driver and guards are left on the road short of the ambush; guards join the fight.
- **Road ahead:** line, dashes, dots, rings or gold coins (`iMapJourneyPathStyle`).
- **Traveller:** arrow, goblin, wolf head or fox, animated (`iMapJourneyIcon`).
- **One switch:** the animated journey always travels without a loading screen where it can; `bMapJourneySeamless` is gone.

## 0.8.0 — hidden icons, smooth zoom

Not yet tested in game.

- **Marker icons are hidden** during the journey; the game would not redraw them for a camera moved by a plugin.
- **Smooth zoom** to a fixed view width (`fMapJourneyViewWidth`, replaces `iMapJourneyZoomOut`).
- **Crash on the third trip** (inside the NVIDIA driver, with video memory nearly full): as a precaution, areas left behind are now freed, as a loading screen would. The cause is not confirmed.

## 0.7.0 — fixes from the first 0.6.0 test

Not yet tested in game.

- **Loading screen still shown on 1.6.1170:** the terrain patch used the 1.7 offset, was refused, and switched the feature off. The offset now follows the game version.
- **Marker icons missing:** the mod no longer places them itself. The map's own pan control gets a light push so the game redraws them.
- **No zoom:** the game overwrites a camera height set directly. The mod now works the mouse wheel control: all the way in, then `iMapJourneyZoomOut` notches back. Replaces `fMapJourneyViewWidth`.
- **Arrival:** fade to black over the map, enemies placed while black, fade in at the destination.
- The log says why a trip used the loading screen, and summarises each journey.

## 0.6.0 — map journey: fixed zoom, road ahead, no loading screen

Not yet tested in game.

- **Marker icons now move with the map.** The game is asked to update them after each camera step; if the icons still stay put, the mod places them itself.
- **Fixed, closer zoom** during the journey (`fMapJourneyViewWidth`), measured on screen so it works with any map mod.
- **The road ahead is drawn** instead of a trail behind, and disappears as it is walked. It continues to the destination even when an ambush stops you earlier.
- **No loading screen** (`bMapJourneySeamless`, experimental): the destination loads behind the unpaused map. Falls back to the ordinary loading screen where it cannot work.
- Flat paper maps: the line and marker are drawn on the map sheet, not at terrain height.

## 0.5.0 — animated map journey, no passive wildlife

### Added

- Optional **animated journey** (off by default, `bMapJourney`): after you confirm map travel, the map stays open, a marker walks the planned road with the camera following, and only then the game loads. An encounter ends the walk with a red cross. Esc, Tab, E, Enter, Space, a mouse click, A or B skips. Unavailable with Sky Above; carriages are unchanged. Not yet tested in game.

### Changed

- Fish, mudcrabs, horkers, mammoths, foxes, deer, livestock and other passive wildlife are never spawned, including modded ones. Creatures are judged by the words in their race and creature names (`sPassiveCreatures`), by being unable to leave the water, and by cowardly AI. Leveled lists that mix them with predators are opened up so only the predators can be picked.
- Giants no longer appear unless `bAllowGiants` is on.

## 0.4.0 — renamed to Roadside Encounters

- The mod is now Roadside Encounters: `RoadsideEncounters.dll`, `RoadsideEncounters.ini`, the data folder `SKSE/Plugins/RoadsideEncounters/`, `RoadsideEncounters.log`, and the SKSE co-save ID `RSEN`.
- On-screen, menu and INI comment text says "encounter" instead of "ambush". INI key names are unchanged.
- All documentation is in English.
- Remove `FastTravelAmbush.dll` before installing; both would intercept fast travel. Earlier entries below use the old name.

## 0.3.2 — Sky Above integration, written against its source

Do not use 0.3.1 together with Sky Above: its carriage hook patched the vtable of Sky Above's `Game.FastTravel` wrapper, writing past the end of that table in `SeamlessFastTravel.dll` (possible crash).

- `Game.FastTravel` is now wrapped with this plugin's own function object instead of a vtable patch, so it nests with Sky Above's wrapper.
- Both travel hooks are installed just after every plugin has handled `kDataLoaded` (where Sky Above installs its own), so this plugin runs first. Sky Above then reads the moved destination and flies there.
- Sky Above follows a linked reference from any destination; that reference is moved too, also for carriage destinations that are not map markers.
- A long flight no longer times out while the camera is away.
- No Sky Above code is used.

Not yet tested in game.

## 0.3.1 — walled cities and camera-flight travel mods

### Fixed

- Fast travel out of a walled city (Whiterun, Solitude and the like, or a city added by a mod) never produced an ambush: the city is its own worldspace, so the trip was treated as crossing worlds. The route now starts at the city's fast travel point, or at its gate, or where the player entered.

### Sky Above (Seamless Fast Travel): not yet tested with the mod

- The map confirmation is now hooked when the map is first opened, and `Game.FastTravel` when a game is loaded, so this plugin decides the destination before a travel mod that wraps the same calls reads it.
- The map marker is moved together with the landing reference, so a mod that aims its camera at the marker flies to the ambush point. Both are put back after landing.
- Enemies, immunity and the restore wait until the travel camera is back on the player and controls are enabled (90 s at most).
- A confirmation passed on a second time no longer rolls a new plan, including for trips with no ambush.

## 0.3.0 — road database, safe placement and carriage interception rewritten

### Why the 0.2.9 scan never became READY (from the supplied log)

- All 3440 plugins parsed and 66,777 LAND records were found, but 22,379 of them failed with "could not resolve exterior cell context": the scanner looked the CELL up in the running game, which returns nothing for cells that were never loaded.
- Any single failure blocked READY, so no cache was written and every start scanned again. The LAND counter in the menu only counted successes.
- It was also slow: the game thread handled 8 LAND records per frame.

### Road database

- Read entirely from the plugin files on background threads (worldspaces, cells, textures, landscape, navmesh, placed actors). No runtime form lookups per cell. A bad record is counted and skipped instead of blocking everything.
- A road is a road-textured sample or a Preferred navmesh triangle. Walkability comes from the navmesh, so landing and spawn points are no longer inside rocks.
- Cached in `RoadData.bin`; rebuilt when the plugin list, a plugin file or the road options change. `RoadData.txt` and `RoadMap_*.bmp` show what was found.
- Routes are searched on a walkable grid that prefers roads, replacing the point graph that could be disconnected.

### Travel

- The whole plan (road, chance, spot, enemies) is made before the landing reference is moved. If no enemy or safe spot exists, the trip is left alone.
- Carriages and script travel: `Game.FastTravel` is hooked; `PositionPlayerEvent::kPre` remains as a fallback.
- A moved destination is recorded in the SKSE co-save and put back.
- No ambush near cities, towns and villages. Walled cities and travel started indoors use the outdoor position.

### Enemies, features

- Candidates are the hostile actors placed around the ambush point by the active plugins, resolved through leveled templates. A group is built around one leader and its faction allies.
- Night raises chance, enemy count and level. Followers are ghosted during arrival immunity.
- Travel time is now computed from road distance (`fUnitsPerGameHour`).

### Removed

- Runtime LAND scanner, texture learner, manual road recorder, `.roads` files and the plugin-wide NPC catalogue.

### Verification

- Core logic: automated tests with synthetic plugins (`tests/`). All game-facing files type-check against CommonLibSSE-NG v22.4.0 with clang.
- Not compiled with MSVC, not linked, not run in the game.

## 0.2.9 — pinned Windows zlib dependency

- Pinned the plugin LAND scanner dependency to xmake-managed static `zlib 1.3.1` and set `system = false`, preventing an unrelated system/MSYS zlib discovery from leaving `zlib.h` unavailable to MSVC.
- Extended `Setup-Dependencies.ps1` to install the package explicitly with `xrepo install -p windows -a x64 -f "shared=false" "zlib 1.3.1"` and fail with a clear message if package installation fails.
- Updated build instructions to reconfigure with `xmake f -c` before building, clearing stale dependency/configuration state.

## 0.2.8 — global plugin LAND database and terrain-safe road extraction

- Replaced the exploration-dependent primary road bootstrap with an offline byte parser for every active ESM/ESP/ESL in `TESDataHandler::files`. The worker reads plugin bytes through `Data/<plugin>`; it does not load Skyrim cells. The parser follows WRLD exterior blocks/sub-blocks and CELL temporary child group type 9, extracting LAND `VHGT`, `BTXT`, `ATXT`, and `VTXT` subrecords.
- Added support for zlib-compressed plugin records and `XXXX` extended subrecord sizes. Partial LAND overrides without VHGT retain the previous complete height/road geometry. Later complete LAND overrides replace the winning cell geometry; deleted LAND removes earlier cell geometry when the context still resolves.
- Main-thread processing resolves raw WRLD/CELL/LTEX FormIDs using the owning plugin, composes overlay alpha in reverse layer order, reconstructs 33x33 terrain height samples, filters high-slope/high-relief samples, thins road masks, and stitches compatible centerline fragments across cell seams.
- Added global cache `GlobalPluginLand.roads` with load-order/settings fingerprint plus output-file size/hash validation. An incomplete plugin scan, malformed LAND payload, or unresolved non-deleted LAND cell context prevents the database from reporting READY; travel remains vanilla rather than silently using partial global coverage.
- Added a 45% per-quadrant coverage filter to reject broad generic ground textures that would otherwise be skeletonized as false roads. Default texture keywords now include specific `dirt02`, `dirtpath`, `grounddirt`, `cobble`, and `stonepath` aliases seen in landscape assets, but not generic `dirt`.
- Tightened terrain surface filtering to 22-degree slope / 110-unit local relief, including cell borders, and raised default landing clearance to 280 units to reduce clipping. This remains a terrain-height heuristic; it cannot detect all placed rock meshes or prove navmesh walkability.
- Added `tests/` smoke-test fixtures for group type 9 LAND nesting, compressed records, `XXXX`, and partial overrides. Standalone parser smoke test passed with GCC and zlib. Full MSVC 14.51 compilation and in-game global scan/arrival tests remain unverified.
- Bumped project version to 0.2.8, loaded-LAND cache schema to 7, and global LAND cache schema to 5.

## 0.2.7 — safe encounter actor creation (crash hotfix)

- Removed the level-retry spawn loop that created actors and immediately called `Disable()` + `SetDelete(true)` for out-of-range levels. Those deleted actors could still be referenced by asynchronous movement/physics tasks.
- Filtered candidate base forms by static base level before creating references. Leveled and player-level-mult bases remain eligible for engine-side resolution. If all static candidates are outside the configured range, only the closest level(s) are used; the mod no longer creates throwaway actors.
- Encounter actors are now created directly at their final position using `TESDataHandler::CreateReferenceAtLocation` in the currently attached exterior cell, instead of spawning at the player and immediately relocating them with `SetPosition`.
- Combat initiation is deferred and staggered on later main-thread updates until both actor 3D and its Havok character controller are available. Pending work uses `ObjectRefHandle` and expires safely without deleting the actor.
- Local and plugin-wide animal candidates must have Aggressive, Very Aggressive, or Frenzied AI aggression. Passive wildlife such as goats and deer is no longer selected as a road ambusher solely because a broad actor/faction hostility check reports hostility.
- Runtime validation is still required. The supplied dumps show the engine crashing in an asynchronous movement task while processing a `kDeleted` Goat/Deer; this change removes the mod's immediate-delete path and passive-wildlife false positives, but does not prove that it is the only interacting cause.
- Bumped project version to 0.2.7.

## 0.2.6 — CommonLibSSE-NG v22.4.0 compile fix

- Fixed MSVC C2440 emitted from `BSSimpleList<RE::GROUP_REACTION*>::begin() const` when range-iterating the const `TESFaction::reactions` member.
- `GetPlayerFactionRelation` and its caller now pass non-const `TESFaction*` values, and iteration selects the non-const `BSSimpleList::begin()` overload. The list is only read; no faction/reaction data is changed.
- Bumped project version to 0.2.6.

## 0.2.5 — route fallback and plugin hostile-NPC catalogue

- Added a one-time cached catalogue of active-plugin `TESNPC` forms. The catalogue includes NPC bases whose membership factions explicitly mark the player as an enemy or have an Enemy fight reaction toward Skyrim.esm `PlayerFaction`.
- Faction catalogue excludes vendor factions, deleted forms, and unique/essential/protected NPC bases. Race/NPC keywords determine the category, and menu/INI category toggles and day/night weighting remain in force.
- Local hostile actor instances around the ambush remain the preferred pool for habitat/region relevance. The plugin-wide catalogue is only used when no local hostile instances are available; it is intentionally described as a broad fallback rather than a habitat-aware spawn resolver.
- Added catalog statistics and optional debug samples to the SKSE log, so an empty result can be diagnosed from inspected/accepted NPC counts and category totals.
- Added `fRoadSnapFallbackDistance` (default 20,000 units). The planner first tries the preferred `fRoadSnapDistance` (default 8,000), then retries with the extended endpoint snap before leaving travel unchanged.
- Nearest-road diagnostics now report actual nearest node distances even when outside the selected snap radius.
- Forces one scan of currently attached/resident LAND cells immediately before route planning. It does not load distant/unloaded cells and is not a complete global Tamriel scan.
- The 0.2.4 linked landing-reference redirect is unchanged; the user's log confirms one successful map redirect with arrival offset 0.0.

## 0.2.4 — landing-reference redirect and active-cell LAND scan

- Map fast travel redirect now resolves the MapMarker's unkeyed Linked Ref and temporarily changes that arrival reference (typically XMarkerHeading). The visible MapMarker reference is only used as the selected travel identity and is no longer mistaken for the player spawn point.
- The landing-reference transform is applied and restored through CommonLib's engine-backed `SetPosition` and `SetAngle` methods, not direct writes to `OBJ_REFR::data`. The applied coordinates are checked before the redirect is armed.
- Carriage/marker travel target resolution uses the linked arrival reference when present.
- Automatic LAND bootstrap now enumerates attached exterior cells using `TES::ForEachCell` and reads `TESObjectCELL::GetRuntimeData().cellLand`. This avoids relying on `TESDataHandler::GetFormArray<TESObjectLAND>()`, which did not produce inspected cells in the user's 0.2.3 runtime log.
- Added periodic scan counters to diagnose whether active cells, `cellLand`, and `LoadedLandData` are available. Map travel trace now reports both the visible MapMarker and actual landing reference, plus queued destination coordinates at `PositionPlayerEvent::kPre`.
- Added detailed route failure reasons: origin coverage gap, destination coverage gap, same snapped node, or disconnected components.
- Bumped generated road cache version to 5.
- This remains incremental runtime scanning, not a whole-Tamriel offline LAND/ESM scan. Unloaded cells are not scanned until their LAND runtime data becomes resident.

# FastTravelAmbush 0.2.0 — source refactor notes

This archive is a development-source refactor, not a compiled/tested release.

## Major changes

- Moved travel interception from `PlayerCharacter::Update` polling to `PositionPlayerEvent::kPre`.
- Added marker-handle-first destination resolution for map fast travel and carriage travel. An unresolved marker cell no longer invalidates the destination.
- Added explicit exclusion for interior and callback-driven position transitions.
- Rewrites the pending target in-place to an exterior road coordinate and clears the marker/callback fields so the engine cannot later resolve the original marker over the redirect.
- Added checks at package-update stages to cancel the ambush if another plugin replaces the queued destination.
- Added arrival verification and a session safety stop if the player does not arrive close enough to the planned road point.
- Added progressive road-texture learning in loaded exterior areas, preserving manually recorded and hand-authored `.roads` routes.
- Improved camp-to-route distance projection, difficulty presets, optional follower/camp scaling, optional time correction, and per-actor follower protection restoration.
- Added build/dependency setup documentation and an explicit runtime test matrix.

## Known incomplete areas

- The in-place queued-target rewrite has not been verified in-game. The one-transition design is implemented without a post-load player teleport, but one-loading-screen behavior still requires runtime testing.
- There is no complete prebuilt Tamriel road dataset. Texture learning is progressive and only samples the currently loaded landscape under the player; road meshes need external/manual route data.
- Modded enemy archetypes are not exhaustively enumerated from every plugin. Loaded hostile instances near the ambush point are candidates; configured fallback EditorIDs can supplement the pool.
- Camp detection checks uncleared locations. It does not yet identify undiscovered locations separately.
- Follower Essential/Protected flags prevent death in common cases but do not provide total damage immunity.
- The optional SKSE-MCP SDK header was not present in the supplied archive. Without it, the project keeps the INI configuration path but compiles the menu page as disabled.
- Visual Studio 2026 and all four game runtimes still require local build and in-game validation. The hardcoded PlayerCharacter update vtable slot and direct target mutation are especially important to test on every runtime.

## 0.2.1 — CommonLibSSE-NG compile fixes

- `Actor::SetPosition` is called with the required `a_updateCharController` argument (`true`) so the spawned actor's character controller is updated after moving it to the selected road position.
- The `RE::UI` singleton pointer in arrival polling is now mutable (`auto*`) because `UI::IsMenuOpen` is a non-const member in the CommonLibSSE-NG headers used by this project.
- No travel-state logic, encounter selection, or destination redirection behavior was otherwise changed.


## 0.2.2 — automatic loaded-LAND bootstrap and earlier map interception

- Added automatic scanning of resident `TESObjectLAND::LoadedLandData` for exterior cells. Both per-quad base textures and six weighted overlay layers are checked; matching masks are thinned into approximate centerlines and written to `AutoScanned.roads`.
- Added cache metadata keyed by plugin load order, plugin file sizes, best-effort plugin timestamps, scanner version and road-texture settings. The cache resets its in-memory inspected-cell set when the fingerprint changes and invalidates independently of manual `.roads` files.
- Auto scan is enabled by default; optional player-position texture sampler and manual recorder are not required. The shipped INI now sets the sampler off.
- Added map fast-travel confirmation hook. It temporarily moves the selected MapMarker's actual landing reference (unkeyed Linked Ref when present) before chaining the original callback, then restores its transform after arrival/cancel/timeout. Carriage marker redirection remains on `PositionPlayerEvent::kPre`.
- Fixed a stale texture-name buffer reference in the LAND sample loop, exposed the count of auto-scanned cells in the menu, made road keywords editable even when the optional sampler is disabled, removed a duplicate per-frame state tick, and updated the no-road-data message to no longer instruct users to record roads.
- Limitation: runtime `LoadedLandData` exists only for terrain currently loaded by the engine. This is incremental scanning, not a global first-launch scan of every unloaded Tamriel cell. A global plugin LAND parser/bundled baseline remains future work.
- Redirect behavior is source-level and not yet validated in-game. No one-loading-screen success is claimed until tested across runtimes and travel overhauls.


## 0.2.3 — CommonLibSSE-NG v22.4.0 callback API compatibility

- Updated the FastTravelConfirmCallback vtable hook from the removed `Run(IMessageBoxCallback::Message)` signature to `operator()(std::uint8_t)`, matching CommonLibSSE-NG v22.4.0.
- Uses button value `1` for the vanilla travel-confirm action (the former `Message::kUnk1` action).
- Corrected `MapMenu::GetRuntimeData()` pointer access and retained the selected map marker through its `NiPointer`.
- Replaced raw-pointer assignment to `NiPointer` with `reset(marker)`.
- Simplified the marker diagnostic format call to avoid an MSVC 14.51 format-checker failure.
