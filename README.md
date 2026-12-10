# Stellaris Engine Fixes

A native `winmm.dll` proxy for **Stellaris on Windows (Steam and GOG 4.5.2–4.6.1, Steam 4.6.2)**: performance
optimizations, interface additions, AI and numeric overflow fixes, fleet automation options and
opt-in gameplay tweaks. It changes the running game in memory; `stellaris.exe` on disk is untouched.

**Multiplayer has not been tested at all, and everything else has had limited testing.** Offline
checks locate every feature in each supported build; they don't prove that every feature behaves
correctly in a running campaign.

- **Download:** the [latest release](https://github.com/Anodarai/stellaris-engine-fixes/releases/latest).
- **Install:** close Stellaris and copy `winmm.dll`, `stellaris-engine-fixes.ini` and, for
  [automatic updates](docs/DETAILS.md#game-compatibility--updater), `sef-updater.exe` beside
  `stellaris.exe` (Steam: **Manage → Browse local files**).
- **Uninstall:** delete `winmm.dll` (and `sef-updater.exe`).
- **Unsupported game build:** the DLL checks the SHA-256 of `stellaris.exe`. On a build it doesn't
  list, such as a newer game update, it installs nothing, shows a notice and the game runs unmodified.
- **Logs:** `stellaris-engine-fixes.log` beside `winmm.dll` says what installed and what didn't;
  up to 10 earlier logs are kept in `sefdata\logs\`.
- **More:** [Detailed guide](docs/DETAILS.md) · [Configuration reference](docs/configuration.md) ·
  [Script storage](docs/script-storage.md) · [Development](docs/development.md) ·
  [Benchmarks](BENCHMARKS.md)

Features marked **NEW** were added in **v0.4.4-beta.1**. Steam Stellaris 4.6.2 support arrived in v0.4.3.

---

## Interface (`[interface]`, on by default)

- **Outliner natural sorting** — Sorts fleets and megastructures naturally by name ("Fleet 2"
  before "Fleet 10").
- **Wars in the outliner** (`outliner_wars`) — A live Wars group showing war exhaustion,
  active and recent battles, incoming enemy fleets, invasions, occupations and unheld claims, plus a
  Hostile block for pirates, monsters and crises. ([more](docs/DETAILS.md#wars-in-the-outliner))
- **Contacts scroll & return** (`remember_contacts_scroll`) — Keeps the scroll position and returns
  to Contacts when closing Diplomacy.
- **View cycling** (`view_navigation`) — Arrows / `Tab` / `Shift+Tab` cycle fleets,
  megastructures and Diplomacy empires.
- **Trade amount entry** (`trade_amount_entry`) — Alt-click trade or market amounts to type a number.
- **Planet queue priority** (`planet_queue_first`) — Ctrl-click to put planet construction at the
  front of the queue (single player).
- **Text selection** (`text_selection`) — `Ctrl+A` and mouse drag selection in every text box.
- **Starbase templates, auto-upgrade & shipyard toggle** (`starbase_templates`,
  `starbase_autoupgrade`, `shipyard_reinforce_toggle`) — Save, apply, edit and share (`SB1:...`)
  station build plans, monthly defense platform auto-upgrade, and a per-shipyard reinforcement
  opt-out (single player). ([more](docs/DETAILS.md#starbase-templates--ship-design-library))
- **Ship design library** (`ship_design_library`) — Save and load ship designs across games and
  empires, reporting missing or locked parts.
  ([more](docs/DETAILS.md#starbase-templates--ship-design-library))
- **Espionage operation repeat** (`espionage_repeat` **NEW**) — Adds a **Repeat** checkbox in the
  espionage operation window to automatically relaunch the same operation after it finishes.

---

## Performance (`[speed]`, `[mimalloc]`, on by default)

None of these change simulation results. See [BENCHMARKS.md](BENCHMARKS.md) for measured gains.

**Loading & saving**
- **File, token & reference caches** (`fast_file_lookups`, `fast_token_rebuild`,
  `fast_deferred_unregister`, `skip_modifier_docs`) — Cuts modded startup time by more than half.
- **Modifier & startup indexes** (`fast_modifier_lookup`, `fast_startup_lookups`,
  `fast_script_reader`, `fast_log_newlines`) — Indexed modifier, trait, static modifier and
  `@variable` lookups, single-pass `$ARGUMENT$` substitution, and linear log newlines.
- **Fast save serialization** (`fast_save_format`, `fast_save_writer`) — A direct save
  writer and integer formatting that produce byte-identical saves, cutting autosave hitches nearly
  in half.

**Simulation & UI**
- **mimalloc allocator** (`[mimalloc]`) — Replaces the game's CRT heap with mimalloc 3.6.1.
- **Tick pacing & smoother wars** (`batch_ticks`, `in_tick_frame_ms`, `smooth_fleet_loop`,
  `smooth_monthly_update`, `batch_sidebar_layout`) — Runs 10-tick days in 2 frames, lets the
  game draw between fleets during long combat ticks and between the month start's long steps, and lays
  out the left sidebar once per rebuild.
- **Simulation hot-path caches** (`skip_empty_combat_entries`, `fast_intel_lookup`,
  `mega_afford_cache`, `fast_income_target`, `ai_distance_cache`, `fast_ship_modifiers`,
  `fast_faction_approval`, `fast_army_names`) — Skips empty combat records, caches AI
  pathfinding distances, searches ship modifiers in one SIMD pass, reads faction approval in place and
  builds army names without temporary strings.
- **Design upkeep & GUI caches** (`design_upkeep_once`, `latest_design_cache`, `ui_power_cache`,
  `fleet_upgrade_cache`, `cursor_path_cache`, `tooltip_cache`) — Computes design upkeep
  multipliers once per category and caches display-only UI queries.
- **Benchmarking & headless mode** (`sef_bench`, `[headless]`) — In-game measurement and a
  no-render runner for benchmarks. ([more](docs/DETAILS.md#console-commands-headless--diagnostics))

---

## AI Fixes (`[ai_fixes]`, on by default from v0.4.1)

Fixes places where the country AI's code disagrees with itself or its defines. They change how AI
empires play and are part of the multiplayer checksum.
- **Economy & building:** `build_plan_keep`, `build_plan_skip_unaffordable`,
  `expansion_refresh_monthly`, `colonizer_idle_days`, `constructor_idle_days`,
  `survey_blacklist_monthly`.
- **War & fleets:** `opportunist_wars`, `war_distance_slope`, `war_plan_check`,
  `boss_threat_floor`, `truce_war_divisor`, `unassigned_fleets_all`,
  `leave_war_enemy_claims`, `rival_priority_to_neutral`.
- **Determinism & ships:** `ai_schedule_from_date`, `ai_random_from_save`,
  `navy_count_queued_new_ships`, `ai_design_random_sections` *(experimental, off by default)*.

---

## Numeric Overflow Fixes (`[numeric_fixes]`, on by default from v0.4.1)

Widens 32- and 64-bit fixed-point arithmetic to prevent late-game and modded wraparound. Ordinary
values are unchanged; results differ only where the game's own arithmetic overflows.
- **Resources & income:** `resource_amount_rounding`, `stockpile_arithmetic`,
  `resource_multiplication`, `income_production_arithmetic`, `income_forecast_arithmetic`,
  `income_target_arithmetic`.
- **Fleets, diplomacy & display:** `fleet_power_arithmetic`, `fleet_stat_arithmetic`,
  `diplomatic_weight_arithmetic`, `fixed_point_conversion`, `military_power_display`.
- **Script math** (`script_math_remainder`) — `@[ x % 0 ]` gives `0` instead of crashing
  the game while it loads.

---

## Fleet Automation (`[fleet_automation]`, on by default) *(4.6.0+)*

Adds toggles to the game's fleet automation settings. They start unchecked on each fleet.
([more](docs/DETAILS.md#fleet-automation))
- **Science** (`science_options`) — Anomalies inside our borders first, easier anomalies first, and
  skip configurable dangerous dig sites.
- **Military** (`military`) — An Automate button with Special Projects, clearing hostiles by
  category, reclaiming occupied systems, and avoiding stronger enemies on the way.
- **Armies** (`army`) — An Automate button that reclaims or invades planets using the game's own
  invasion check, and can split between a system's planets and merge back.

---

## Gameplay, Galaxy, Achievements & Modding (off by default)

- **Stockpile decay** (`[gameplay] stockpile_decay`, `stockpile_decay_sell`) — Stockpiles may
  exceed their cap; the excess decays daily and is gone by the 30th. On 4.6.2, empires with the Sell
  surplus policy sell what decays. ([more](docs/DETAILS.md#gameplay-options))
- **Multiplicative modifiers** (`[gameplay] multiplicative_modifiers`) — Listed modifier
  keys combine as `(1+a)(1+b)-1` instead of adding up. ([more](docs/DETAILS.md#gameplay-options))
- **Empire focus off** (`[gameplay] disable_empire_focus`) — Focus cards are never
  achieved, which also skips their daily checks.
- **Modifier cascade gate** (`[gameplay] modifier_cascade_gate`) — Skips cascading
  country and relay modifier updates to children when the rebuilt parent is unchanged.
- **Spawned systems** (`[galaxy] spawn_lane_clearance`, `fast_hyperlane_distances`) — Hyperlanes of
  systems created by `spawn_system` cross no other lane; the distance table is updated instead of
  rebuilt.
- **Achievements with mods** (`[achievements] allow_modded`) — Achievements can be earned
  with a modified checksum; the checksum multiplayer compares is unchanged.
- **Script storage** (`[script_storage]`, on) — Global and per-save stores in `sefdata\` through
  `log = "@sef:..."`. ([reference](docs/script-storage.md))
- **Multiplayer checksum** (`[multiplayer] settings_in_checksum`, on) — Result-changing settings
  that are on enter the game's checksum, so only players with the same settings play together.

---

## Optional launcher mods

The release ZIP's `mods` folder holds normal Stellaris mods. Copy a folder into
`Documents\Paradox Interactive\Stellaris\mod\` and enable it in the launcher playset; copy it again
after updating the DLL. See the [list](docs/DETAILS.md#optional-launcher-mods).

## Building

Visual Studio 2022 or later (or the Build Tools) with the C++ x64 tools and a Windows SDK; Python
3.10+ for the validation runner. `build.bat` writes `winmm.dll`, `stellaris-engine-fixes.ini` and
`sef-updater.exe` to `build\winmm\`. See [Development](docs/development.md).
