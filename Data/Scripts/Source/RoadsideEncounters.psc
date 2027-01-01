Scriptname RoadsideEncounters Hidden
{Native functions of the Roadside Encounters SKSE plugin, API version 1.}

; API version. Returns 0 if the plugin is not loaded (the call fails and Papyrus logs it).
int Function GetVersion() global native

; Switches an encounter from an encounter file on or off (saved with the game). False: no such id.
bool Function SetEncounterEnabled(string asId, bool abEnabled) global native

; The next eligible fast travel has this encounter. "" means an ordinary ambush. False: no such id.
bool Function ForceNextEncounter(string asId) global native

; The next eligible fast travel has no encounter.
Function SetNextTripSafe() global native

; True while the journey is playing on the map.
bool Function IsJourneyActive() global native

; True if the player has had this encounter (arrived at it, ran from it or passed it).
bool Function IsEncounterDone(string asId) global native

; Forgets that, so a "once" encounter can happen again.
Function ResetEncounter(string asId) global native
