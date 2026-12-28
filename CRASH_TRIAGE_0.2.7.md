# Crash triage — FastTravelAmbush 0.2.7

## What the supplied evidence shows

Both supplied crash dumps report the same access violation in the Skyrim movement stack (`IMovementMotionDrivenControl::Func2`, read near `0x1F8`) on a worker thread. One dump's scanned objects include a deleted Deer with no usable FormID; the other includes a deleted Goat with no parent cell. The matching `FastTravelAmbush.log` records a three-Goat encounter immediately before the second crash.

This correlation makes the 0.2.6 spawn retry loop a high-priority source-level suspect. That loop called `PlaceObjectAtMe`, inspected the newly created actor's level, then called `Disable()` and `SetDelete(true)` before retrying. An actor can have engine movement/physics work outstanding after its reference is deleted. The dump does not prove that this is the only cause; creature animation/physics plugins and engine task timing can also participate.

## Changes in 0.2.7

- Select level-compatible base forms before creating any actor. If every static candidate is out of range, choose the closest base level; do not spawn throwaway actors.
- Create each actor directly at the final road position in an attached exterior cell.
- Do not call `StartCombat` in the creation frame. Queue an `ObjectRefHandle`, stagger combat starts, and wait for both loaded 3D and a valid character controller.
- If the actor does not initialize within ten seconds, drop the pending combat request and leave its native AI untouched. The mod does not delete the actor as a fallback.
- Exclude passive wildlife from animal ambush candidates unless its AI aggression is Aggressive, Very Aggressive, or Frenzied. This prevents goats/deer from being classified as ambushers solely by a broad hostility result.

## Test protocol

1. Keep the same Skyrim runtime (the supplied dumps are from 1.6.1170) and the same mod list for the first comparison.
2. Install the 0.2.7 build over the development plugin, keep `bTrace=true` and `bDebugLog=true`, and start from a clean load where no previous ambush actors are already spawned near the destination.
3. Repeat Darkshade → Falkreath once. Record the full `FastTravelAmbush.log` from the travel confirmation through at least 30 seconds after arrival, and retain the new crash dump if it still occurs.
4. Look for `Level-safe spawn pool`, `Spawned encounter actor`, `Deferred combat started`, or `Deferred combat expired` messages. There must be no log showing a spawn candidate being disabled/deleted for a level retry.
5. If a crash persists, repeat once with creature/animal encounters disabled in the menu/INI. If that prevents the crash, the next step is to isolate creature animation/physics compatibility; if it still crashes, compare the new faulting object and task stack before changing more spawn behavior.

Do not treat this source package as proven crash-free until the same scenario passes in-game. This package has not been compiled with the user's MSVC installation in this environment.
