# Stellaris Gameplay Fixes

One script mod for Stellaris 4.6 with the fixes from this folder that work without the
Stellaris Engine Fixes DLL. It also runs alongside the DLL.

| Fix | What it does | Files | Also available alone as |
|---|---|---|---|
| Hunker Down | You can always end Hunker Down, also on a planet that has no storm shelter (after conquest, for example). | `common/decisions/zz_sef_hunker_down_decisions.txt` | `sef_hunker_down_fix` |
| Dead-end systems | The AI claims free systems enclosed by its own territory instead of leaving them empty. | `common/defines/zz_sef_ai_expansion.txt` | `sef_ai_expansion` |
| Absolute Xenophile council | The council modifier is refreshed only when its value changes, not on every leader assignment. This saves late-game time; the bonus is the same. | `events/!!_sef_forceofwill_council.txt` | `sef_xenophile_council_refresh` |

To leave a fix out, delete its files.

## Install

Copy `sef_gameplay_fixes.mod` and the `sef_gameplay_fixes` folder into
`Documents/Paradox Interactive/Stellaris/mod` and enable **Stellaris Gameplay Fixes** in the
launcher playset. Turn off the three standalone mods; they are not needed with this one.
It changes the checksum, so everyone in a multiplayer game needs it.

## Compatibility

It replaces the decision `decision_stop_hunker_down`, the define `EXPANSION_CUT_OFF_SYSTEM_PRIORITY`
and the events `forceofwill.2005` and `.2006`.
Other mods that change these conflict. The "already exists" entries for them in `error.log` are expected.

The files are copies of the standalone mods' files under the same paths: change both.
