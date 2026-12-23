# Stellaris Engine Fixes: detailed guide

Detailed reference linked from the [README](../README.md). Every setting, its default and its
effect are in the [configuration reference](configuration.md); the log format, `sef_bench` and
validation are in [Development and diagnostics](development.md).

## Configuration & Logs

Settings live in `stellaris-engine-fixes.ini` beside `winmm.dll`; edit it while the game is closed.
- The supplied INI turns on the interface, performance, AI, numeric and fleet automation features, script storage and the update check. `ai_design_random_sections` (experimental), `[gameplay]`, `[galaxy]`, `[achievements]`, `[headless]` and multiplayer script storage are off.
- Speed features with a `..._verify=1` key can run the game's original code alongside the shortcut and log any difference.
- Release builds omit `*_verify` and `[diagnostics]` from the packaged INI; add keys manually or use `build.bat dev`.
- `stellaris-engine-fixes.log` beside the DLL is new on each launch. With `[logging] keep_logs=1` (default) the previous one is first moved to `sefdata\logs\stellaris-engine-fixes_<UTC time it was last written>.log`; `old_logs_limit` (default `10`) is how many old logs that folder holds, the oldest being deleted at launch (`0`: no limit). With `keep_logs=0` the previous log is overwritten. Lines look like:
  ```text
  2026-11-11T18:30:00.123Z INFO  fleets | hooks installed
  2026-11-11T18:30:00.145Z WARN  file_lookups | GetFileAttributesExW isn't imported; only opens are answered
  2026-11-11T18:30:00.167Z ERROR token_strings | failed to hook RebuildLookup; off
  2026-11-11T18:30:00.189Z STATS startup | setup_ms=41
  ```
- Split at the first ` | ` to parse timestamp, level (`ERROR`/`WARN`/`INFO`/`DEBUG`/`STATS`), and component. `STATS` lines use space-separated `key=value` pairs.

## Interface Details

### Fleet sorting

Click **Reorder Fleets** to the left of **Reorder Colonies** on Overview, or next to Outliner Settings
on Ships. Each click cycles through **Name**, **Oldest first**, and **Game order**. The tooltip shows the
current and next order. The list refreshes while paused, and both tabs share the order. With script
storage enabled, the chosen order and recorded fleet dates follow each save.

### Wars in the Outliner

Adds a **Wars** group to the outliner's Overview tab (display-only, refreshes once per second, safe in multiplayer). Each war block shows exhaustion, active battles, enemy fleets in or heading to your territory, planets being invaded/bombarded, occupied systems/planets, unheld claims, and recent battles. Non-war enemies (pirates, fauna, crises) appear in a **Hostile** block. Click a war title to collapse/expand, or any row to focus the camera.

### Starbase Templates & Ship Design Library

- **Starbase templates** (`starbase_templates`): Adds a **Templates** button on the Starbase tab (and waystation view) for starbases, orbital rings, deep space citadels, and waystations (SP, requires `[script_storage] enabled=1`). Save per-save (`[S]`) or global (`[G]`) templates, apply staged build plans, edit/create templates in the side panel, or share via `SB1:...` clipboard codes. **Reserve** sets a minimum stockpile that plans keep: Alloys only in simple mode (presets, a number or a percentage of storage), or one rule per resource in advanced mode; a plan waits rather than queue something that would go below it.
- **Defense platform auto-upgrade** (`starbase_autoupgrade`): Adds a monthly auto-upgrade toggle icon on the Defenses tab (SP, stored in the save's `sefdata` sidecar).
- **Shipyard reinforcement toggle** (`shipyard_reinforce_toggle`): Adds a checkbox on the Shipyard tab to exclude that shipyard from automatic fleet reinforcement (SP, stored in the save's `sefdata` sidecar).
- **Ship design library** (`ship_design_library`): Adds a **Design library** button in the ship designer to save and load designs across games/empires via the global `sefdata` store. Loading always creates a new design and reports missing or locked components.

## Fleet Automation

New toggles in the fleet automation settings (Stellaris 4.6.0+, stored in the fleet's own automation order so they persist in saves and multiplayer):
- **`science_options=1`:** Owned anomalies first, easier anomalies first, and skip dangerous dig sites (`dangerous_dig_sites` in INI; mods can extend via `sef/dangerous_dig_sites.txt`).
- **`military=1`:** Adds **Automate** to military fleets with Special Projects, Clear hostiles by category (`types_<category>` in INI; mods can extend via `sef/hostile_types.txt`), and Reclaim occupied systems, skipping targets where fleet power is below `hostile_power_percent` (default 150%) or blocked by stronger hostiles on the way.
- **`army=1`:** Adds **Automate** to army transports to reclaim owned planets or invade enemy planets using the game's invasion check, plus **Split between planets** to split across multiple target planets in a system and re-merge when done.

## Gameplay Options

On 4.6.2, the **Empire Quotas** tab on the galaxy setup screen can set minimums, maximums or
percentages for randomly generated empires. See [the configuration reference](configuration.md#empire-quotas--empire_quotas)
for lobby availability and INI rule syntax.

- **Stockpile decay** (`stockpile_decay=1`, `stockpile_decay_strength=100`): Lets income, trades, and events exceed stockpile caps; the excess decays daily and clears by the 30th of the month. Larger excesses decay faster; strength `0` decays linearly. Nothing is written to saves; turning it off re-clamps on the next stockpile change.
- **Multiplicative modifiers** (`multiplicative_modifiers=1`, `multiplicative_modifier_keys`): Listed keys (default `*empire_size*_mult, *_upkeep_mult`, `*` wildcard) combine sources as `(1+total)(1+value)-1` instead of adding, preventing stacked reductions from reaching −100%.

## Script Storage & Multiplayer

- **`[script_storage]`:** Lets Paradox scripts persist numbers and recorded script blocks via `log = "@sef:..."` effects and triggers into `sefdata\global.txt` and per-save sidecars in `sefdata\`. Off in multiplayer unless `multiplayer=1` (experimental).
- **`[multiplayer] settings_in_checksum=1`:** Folds every active result-changing setting (`[numeric_fixes]`, `[ai_fixes]`, `[galaxy]`, `[gameplay]`, `[fleet_automation]`) into the game's checksum so multiplayer peers stay in sync. Pure speed and display-only settings leave the vanilla checksum untouched.

## Optional Launcher Mods

Copy any folder from `mods/` into `Documents\Paradox Interactive\Stellaris\mod\` and enable it in the launcher playset (re-copy after DLL updates):

- **`sef_starbase_templates_ui`** — Dark backdrop, highlighted Apply button, and framed rows for the Starbase Templates panel.
- **`sef_ship_design_library_ui`** — 16-point styled rows and configurable `.gui` placement for the Ship Design Library.
- **`sef_fleet_automation_text`** — Localisable labels plus a cog **Options** panel (with **Apply to all**) for `[fleet_automation]`.
- **`sef_outliner_wars_ui_vanilla`**, **`sef_outliner_wars_ui_tiny`**, **`sef_outliner_wars_ui_uiod`** — One-line rows for the Wars outliner group, for the vanilla outliner, Tiny Outliner and UI Overhaul Dynamic. Enable at most one.
- **`sef_giga_user_preset`** — Saves your Gigastructural Engineering settings as **My Preset** and loads them in a later game from a card on Gigastructures' opening screen. Needs Gigastructural Engineering (load it after that), this DLL and `[script_storage] enabled=1`; loading is single player only.
- **`sef_ai_expansion`** — Raises the AI's priority for claiming empty dead-end systems inside its own territory. A defines mod; works without the DLL.
- **`sef_xenophile_council_refresh`** — Absolute Xenophile empires re-add their council modifier only when the council's species count changes, instead of on every leader assignment (a measurable share of late-game modifier recomputation). Same multipliers as vanilla; works without the DLL.

- **`sef_gameplay_fixes`** — Bundles the standalone Hunker Down, AI expansion, and Absolute Xenophile council fixes into one launcher mod. Copy both its folder and `sef_gameplay_fixes.mod`. Disable the individual copies if you enable the bundle. [Installation and compatibility](../mods/sef_gameplay_fixes/README.md)
- **`sef_hunker_down_fix`** — Brings back **End Hunker Down** on colonies that lost their storm shelter. Works without the DLL.
- **`sef_enclave_renewal`** — Renews supported enclave deals you already purchased on Stellaris 4.6 with Leviathans. Copy both the folder and the `sef_enclave_renewal.mod` file. See [Enclave Auto-Renewal](../mods/sef_enclave_renewal/README.md) for spending, notifications and compatibility.
- **`sef_ai_economy`** — Experimental gameplay mod that changes AI economic plans, colony automation and investment choices.

## Console Commands, Headless & Diagnostics

- `sef_bench [seconds]` (`stop`, `show`, `combat on|off`) — Measures days/sec and main-thread split (simulation, in-tick frames, between-tick frames).
- `sef_spawn test [count] [initializer]` (`show`, `stop`) — Measures `spawn_system` phases and lane crossings.
- **`[headless]`** (`enabled=1`, `hide_window=1`, `sound=0`, `device=warp`, `affinity=...`, `threads=N`, `run_speed=5`) — Skips most rendering for benchmarks and unattended runs. Draws one frame every five seconds by default to curb memory growth.
- **`[diagnostics]`:** `ai_fleet_country`/`ai_fleet_system` (AI fleet trace), `spawn_trace=1`, `hyperlane_distances_verify=1`, `frame_probe=1` (dev build).

## Game Compatibility & Updater

- The DLL checks the SHA-256 of `stellaris.exe` against its allowlist (Windows Steam & GOG 4.5.2–4.6.2). Unsupported builds run vanilla without patching.
- Place `sef-updater.exe` beside `winmm.dll` with `[updates] check_on_startup=1` to check GitHub releases at startup, verify SHA-256 digests, install the packaged DLL and crash reporter, merge new INI defaults while preserving your settings, and back up replaced files with `.previous`. If you already have an updater from an earlier release, copy the v0.4.5 `sef-updater.exe` from the ZIP once to enable crash reporter installation. Stable builds do not auto-update to beta pre-releases (`vX.Y.Z-beta.N`); if the installed DLL does not support the current `stellaris.exe` and no newer stable release does, the updater offers the newest compatible beta with a warning that it is untested and may break.
- Manual INI merge: `sef-updater.exe --merge-ini "C:\Downloads\stellaris-engine-fixes.ini"`.
- Release packaging: set `SEF_RELEASE_VERSION` in `src/core/release_version.h` (`X.Y.Z` for stable, `X.Y.Z-beta.N` for a beta pre-release) and push the matching `v...` tag. The release workflow runs `package-release.ps1`, the tests that need no game executable, and publishes the ZIP and its `-game-sha256.txt` with `release-notes/<tag>.md` (as a GitHub pre-release for `-beta.N` tags, or as Latest for stable tags).

## Build & Test

Requires Visual Studio 2022 or later (C++ x64 tools and a Windows SDK) and Python 3.10+.

```bat
build.bat       :: release build
build.bat dev   :: dev build with 30 s STATS summaries
build.bat dll   :: winmm.dll + ini only
```

```powershell
python tools/validate_builds.py --exe 'D:\Games\Stellaris\stellaris.exe'
python tools/validate_builds.py                   # every exe in executables\ (stellaris_461_steam.exe, ...)
python tools/validate_builds.py --version 4.6.1   # only that version from executables\
```

The runner builds, runs the unit tests, then the pattern tests and a start-up test against each
executable. The start-up test runs the exe with the built DLL, borrowing the game's other DLLs from
`--steam-game` / `--gog-game`; `--skip-startup` leaves it out.
