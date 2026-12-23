# Configuration reference

Edit `stellaris-engine-fixes.ini` beside `winmm.dll` in the game folder, then restart Stellaris for the changes to take effect. The defaults below are those in the [supplied configuration](../stellaris-engine-fixes.ini); use `0` to disable a switch and `1` to enable it unless its description specifies another value.

In-game testing covered selected features. The Empire Quotas lobby was tested as host. Multiplayer
synchronization and campaigns with a second player remain unverified.

The default configuration enables interface improvements, performance changes, the replacement memory allocator, bug fixes, AI fixes, numeric fixes, the fleet automation options, script storage, log retention and the update check. Gameplay changes, galaxy fixes, modded achievements, headless mode, verification modes, large-page allocation and multiplayer script storage are disabled. Before 0.4.1 the AI and numeric fixes were off by default; an INI kept from an earlier release (or merged by the updater) keeps the values you had. Keep the section headers when editing, because settings such as `enabled` have different meanings in different sections.

## Interface — `[interface]`

| Setting | Default | Effect |
|---|---:|---|
| `fleet_sort` | `name` | Initial military outliner order. `name` sorts naturally with older fleets first when names match, `date` sorts oldest first, and `vanilla` uses the game's order. Each click on **Reorder Fleets** on Overview or Ships advances to the next order and refreshes the list, including while paused. The tooltip shows the current and next order. With script storage enabled, the save keeps the choice and dates. For old saves, the oldest surviving ship supplies the initial fleet date. |
| `species_search` | `1` | Adds a search box to the species list. Matches species and subspecies names regardless of case or accents. |
| `species_keep_scroll` | `1` | Retains the species list's scroll position when the view is reopened and when rows refresh. |
| `species_fast_list` | `1` | Refreshes the list at most twice a second during ordinary play. Player actions refresh immediately. Batches layout and skips unnecessary work for rows outside the visible list. |
| `remember_contacts_scroll` | `1` | Restores the Contacts list's scroll position. Closing Diplomacy returns to Contacts when Contacts opened it. |
| `view_navigation` | `1` | Use the arrows, Tab or Shift+Tab to cycle through fleets of the same class, megastructures, and empires in Diplomacy. |
| `trade_amount_entry` | `1` | Alt-click an amount or its **+** or **−** button in an empire deal or the market's monthly trade window to enter an amount in the game's text popup. The input receives keyboard focus automatically. |
| `planet_queue_first` | `1` | Ctrl-click when adding planet construction to place the new item at the front of that planet's queue. This shortcut is disabled in multiplayer. |
| `text_selection` | `1` | Enables Ctrl+A to select all text and left-button drag to select part of it. Password boxes use keyboard selection. |
| `starbase_templates` | `1` | Adds the Templates panel to owned stations in single player. Requires `[script_storage] enabled=1`. The optional launcher mod [styles the panel](DETAILS.md#optional-launcher-mods). |
| `starbase_autoupgrade` | `1` | Adds a per-starbase toggle for monthly defense platform upgrades. Requires `[script_storage] enabled=1` and single player. |
| `shipyard_reinforce_toggle` | `1` | Adds a per-shipyard checkbox that controls whether automatic fleet reinforcement can use it. Requires `[script_storage] enabled=1` and single player. |
| `ship_design_library` | `1` | Adds the Design Library button to the ship designer. Requires `[script_storage] enabled=1`. Saving and deleting library entries are available in single player. The button and panel positions come from the optional [launcher mod](DETAILS.md#optional-launcher-mods); the former `ship_design_library_x` and `ship_design_library_y` settings are no longer read. |
| `outliner_wars` | `1` | Adds a **Wars** group at the top of the outliner's Overview tab: one block per war (war exhaustion, battles, enemy fleets in or heading to your territory, planets invaded or bombarded, occupied systems and planets, unheld claims, recent battles) and a **Hostile** block for enemies you are not at war with. Click a war's title to collapse or expand it, anything else to centre the camera on it. Display only, refreshed once a second; the optional `sef_outliner_wars_ui_*` launcher mods give it one-line rows. The group can't be moved or hidden in the game's outliner options; turn it off here. |
| `espionage_repeat` | `1` | Adds a **Repeat** checkbox next to *Commence When Ready* in the espionage operation window (Create and Ongoing). When checked, the spy network automatically relaunches the same operation (keeping its target and *Commence When Ready* state) on the next game day after it finishes, once costs, infiltration and cooldowns are met. Aborting or manually launching another operation clears it. Stored per save in the `sefdata` sidecar when `[script_storage] enabled=1`. |

Megastructures use natural name order.

## Memory allocation — `[mimalloc]`

The replacement allocator changes how the game obtains and releases memory. Large pages are optional and remain disabled in the supplied configuration.

| Setting | Default | Effect |
|---|---:|---|
| `enabled` | `1` | Replaces the game's memory allocator with mimalloc at startup. Set this to `0` to retain the game's allocator while keeping the other features enabled. |
| `reserve_huge_os_pages` | `0` | Amount of memory, in GiB, to reserve at startup using huge pages, with a fallback to smaller large pages. `0` disables the reservation. Reserved memory remains committed to the game until it exits. |
| `allow_large_os_pages` | `0` | Allows mimalloc to use 2 MiB large pages for other allocations, with the Windows privilege described below. Arenas are then committed up front, as large pages must be. With `0`, memory is committed as the game uses it. |
| `purge_delay` | `10000` | Delay in milliseconds before mimalloc attempts to release unused memory to Windows; the supplied value is 10 seconds. |

Large pages require the Windows **Lock pages in memory** user right. On systems with Local Security Policy, this is under `secpol.msc` → **Local Policies** → **User Rights Assignment**; restart Windows after changing it. Keep reservations below the available physical memory, allowing room for Windows and other programs. Fragmentation can prevent a large reservation even when enough total memory is free, and the startup log records how much was actually reserved. The allocator uses ordinary pages for memory it cannot obtain this way.

Additional mimalloc options can be added to this section using their option names without the `MIMALLOC_` prefix. For those forwarded options, an existing matching environment variable takes precedence over the INI value. The mod handles `enabled` and `reserve_huge_os_pages` itself. Don't add `arena_eager_commit=1`: it commits whole arenas up front, which in one game meant 16 GB committed for 7 GB in use.

## Performance — `[speed]`

These options are intended to reduce repeated work while preserving simulation results. Frame pacing also trades some visual smoothness during simulation for faster game days, so its effect is different from a general increase in rendering performance.

### Simulation and rendering

| Setting | Default | Effect |
|---|---:|---|
| `in_tick_frame_ms` | `0` | Minimum interval, in milliseconds, between frames drawn from inside the simulation. The default `0` keeps the game's own timing. `33` allows roughly 30 such frames per second during long ticks, which was about 9% faster on one measured save but looks choppier. Values are limited to `0`–`1000`. This is not a general cap on the game's frame rate. |
| `batch_ticks` | `1` | At the fastest game speed, groups the day's ten simulation ticks into two batches instead of the usual five, preserving the boundaries where AI and daily commands are processed. This is disabled in multiplayer. |
| `fast_intel_lookup` | `1` | Caches cloaking-detection information during each automated-fleet pathfinding search instead of repeatedly scanning the same lists. |
| `skip_empty_combat_entries` | `1` | Skips creating empty combat records for fleets that have no combat participants, because a missing record already represents the same empty state. |
| `mega_afford_cache` | `1` | Checks whether an AI empire can afford a megastructure once per placement search instead of repeating the check for each candidate system. |
| `smooth_fleet_loop` | `1` | During big wars a 0.1-day tick can spend 50–100 ms on fleet combat without drawing. This lets the game draw a frame between two fleets there when one is due, as it already does between ships later in the same tick. On a 2450 save, a third fewer frame gaps over 33 ms at no measurable cost; results are unchanged. Single player only. |
| `smooth_monthly_update` | `1` | The first day of a month can take over a second late in a game, and twice it runs 100–300 ms without drawing: while it reassigns jobs on every planet and, from 4.6.0, while psionic auras and other monthly updates run. This lets the game draw a frame between those steps when one is due. On a 2450 save the month-start pauses after the largest fell from 190–300 ms to 105–170 ms; results are unchanged. Single player only. |
| `batch_sidebar_layout` | `1` | Lays out the left sidebar once after its buttons are reinserted each frame, instead of after every button. `0` keeps the game's layout. |
| `ai_distance_cache` | `1` | When an AI empire sorts its fleets by distance to a military target, measures each fleet's path once per sort instead of on every comparison. About 6.5% less time per day on a slow late-game save. |
| `fast_ship_modifiers` | `1` | Every ship stat searches the ship's modifier list twice; both searches now run in one pass, 8 entries at a time (4 without AVX2). |
| `fast_integer_division` | `1` | Speeds up exact division in the numeric fixes when the divisor magnitude fits in 32 bits. |
| `fast_numeric_ship_modifiers` | `1` | Speeds up modifier lookups used by the numeric fixes for ship stats, damage and design calculations. |
| `component_damage_cache` | `1` | Reuses weapon and strike craft damage for identical inputs. Requires one of the fleet arithmetic fixes. |
| `ship_power_cache` | `1` | Reuses military power for identical formula inputs. Requires `fleet_power_arithmetic`. |
| `ai_fleet_hull_cache` | `1` | Reuses current and maximum fleet hull totals during one empire's AI update. Requires `fleet_stat_arithmetic`. |
| `fast_neutral_arithmetic` | `1` | Skips zero adjustments and scaling by zero or one in the fleet arithmetic fixes. |
| `fast_modifier_merge` | `0` | Experimental. Speeds up some unscaled additions to modifier lists. |
| `fast_modifier_clone` | `0` | Experimental, 4.6.0+. Shares copies of unchanged modifiers during a rebuild. Measured 3.6–4.9% less time per day on two year-2450 saves. |
| `fast_design_values` | `1` | On 4.6.0+, reuses ship design values while their inputs stay the same, including when fleets merge. Measured 5.3% less time per day on a slow year-2450 save. |
| `fast_trigger_dispatch` | `0` | Experimental. Speeds up Boolean triggers in plain AND trees. Timing varied from 7.0% less time per day on a slow year-2450 save to 3.4% more on a lighter save. |
| `fast_combat_targets` | `0` | Experimental. Reuses identical placeholder rows during a combat targeting pass. |
| `combat_controller_cache` | `0` | Experimental, single player only. Reuses controller flags during a fleet's targeting pass. |
| `fast_bypass_lookup` | `0` | Experimental. Reuses bypass membership lookups within one path search. |
| `fast_faction_approval` | `1` | Faction demand approval copied the empire's and the faction's whole modifier lists to read one value; the value is now read in place, about 6 times less work per call. Stellaris 4.6.0 and later. |
| `fast_army_names` | `1` | Naming a new army goes through the names of every army the empire owns, building each name's text out of temporary strings; with many new armies at a month start that adds up. The same text is now written into one reused buffer. Same names; a few milliseconds per month start. |
| `design_upkeep_once` | `1` | Computes each economic category's upkeep multipliers once inside a ship design's upkeep evaluation instead of once per component. Exact; helps both the AI and the interface. |
| `latest_design_cache` | `1` | Caches the latest ship design and design upkeep lookups within per-frame interface updates. Display only; suspended during ticks and queued commands. |
| `ui_power_cache` | `1` | Caches fleet military power within per-frame interface updates. Display only. |
| `fleet_upgrade_cache` | `1` | Caches whether the selected fleet's upgrade is affordable for its Upgrade button. Display only. |
| `cursor_path_cache` | `1` | Caches whether the selected fleets can move to the system under the galaxy cursor, for the cursor and hover indicator. Display only. |
| `tooltip_cache` | `1` | Reuses the hovered tooltip while the mouse and inputs are idle, for up to `tooltip_cache_ms`. Display only. |
| `tooltip_cache_ms` | `250` | Maximum age of a cached tooltip, in milliseconds. |
| `fast_income_target` | `1` | Calculates how many identical rounds the AI's income-target loop needs, avoiding very long pauses in extreme economies. It falls back to the game's loop when the shortcut cannot represent the result safely. The separate `income_target_arithmetic` fix takes precedence when installed. |

The single-player restrictions on `batch_ticks` and `smooth_fleet_loop` do not also disable `in_tick_frame_ms`, although multiplayer behavior remains untested for the entire mod.

### Loading

| Setting | Default | Effect |
|---|---:|---|
| `fast_file_lookups` | `1` | Uses cached folder listings to answer repeated unsuccessful file lookups while the game searches its own files and mounted mods. |
| `fast_token_rebuild` | `1` | Extends the script keyword text table with newly discovered entries instead of rebuilding the entire table whenever a keyword is added. |
| `fast_deferred_unregister` | `1` | Avoids scanning the deferred-reference list when an object is known to have no registered entries. |
| `skip_modifier_docs` | `1` | Skips generating the modifier reference in `logs/script_documentation/modifiers.log`. Set it to `0` if you need that documentation for mod development. |
| `fast_modifier_lookup` | `1` | Answers modifier lookups by name from an index kept as the definition list grows, instead of searching the list from the start. About 4 seconds off a load with Gigastructures and Guilli's Planet Modding Framework. With `fast_startup_lookups` on, that setting handles dynamic modifiers and this one the lookups from script. |
| `fast_startup_lookups` | `1` | Replaces linear scans at startup (modifier definitions, global `@variables`, effect instance removal) with hash tables and a backward scan. |
| `fast_script_reader` | `1` | Single-pass `$ARGUMENT$` substitution and text replacement, plus (4.6.0+) indexed trait and static modifier lookups. About 0.25 s of a 12.7 s modded 4.6.1 load. |
| `fast_log_newlines` | `1` | Converts the game's log newlines in one linear pass instead of a quadratic loop. Same log contents; helps most with `skip_modifier_docs=0`. |
| `fast_save_format` | `1` | Formats the eight integer and fixed-point formats the save writer uses with plain integer code instead of the C runtime's `printf`. Checked against the C runtime at startup; saves are byte-identical. |
| `fast_save_writer` | `1` | Writes save text directly into the save buffer without temporary tokens, per-tab writes or repeated string scans. Saves are byte-identical; autosave hitches are nearly halved. |

### Verification modes

These switches add checks to their corresponding enabled performance feature and write mismatches to `stellaris-engine-fixes.log`. They add work and can remove the performance gain, so they are intended for diagnosis rather than ordinary play. A verification switch does not enable its corresponding feature by itself.

| Setting | Default | Check performed when enabled |
|---|---:|---|
| `fast_intel_verify` | `0` | Compares each cached detection lookup with the game's original lookup and uses the original answer. |
| `mega_afford_verify` | `0` | Compares each cached affordability answer with the game's original check and uses the original answer. |
| `income_target_verify` | `0` | Lets the second and third income-target rounds run and checks that they add the same amounts as the first before skipping later rounds. It does not replay the full skipped loop. |
| `fast_file_lookups_verify` | `0` | Checks cached missing-file answers against the file system and uses the file system's answer. |
| `fast_token_rebuild_verify` | `0` | Runs the game's full keyword-table rebuild on every sixteenth incremental call and compares the resulting strings. |
| `fast_deferred_unregister_verify` | `0` | Checks proposed skips against the actual deferred-reference list and calls the original unregister operation if a supposedly absent entry is found. |
| `ai_distance_verify`, `fast_ship_modifiers_verify`, `fast_faction_approval_verify`, `fast_army_names_verify`, `fast_modifier_lookup_verify`, `fast_startup_lookups_verify`, `fast_script_reader_verify`, `design_upkeep_once_verify`, `latest_design_cache_verify`, `fleet_upgrade_cache_verify`, `cursor_path_cache_verify`, `tooltip_cache_verify` | `0` | Also run the game's own code for each answer, use the game's answer and log any difference. |
| `fast_integer_division_verify`, `fast_numeric_ship_modifiers_verify`, `component_damage_cache_verify`, `ship_power_cache_verify`, `ai_fleet_hull_cache_verify`, `fast_neutral_arithmetic_verify`, `fast_modifier_merge_verify`, `fast_modifier_clone_verify`, `fast_design_values_verify`, `fast_trigger_dispatch_verify`, `fast_combat_targets_verify`, `combat_controller_cache_verify`, `fast_bypass_lookup_verify` | `0` | Compare the optimization with the original calculation or evaluation. Add these keys by hand when using the release INI. |

The console command `sef_bench [seconds]` measures game-day throughput and time spent in simulation and rendering. It is unavailable in Ironman and multiplayer; command details and log formats are in [Development and diagnostics](development.md).

## Numeric fixes — `[numeric_fixes]`

The numeric fixes are enabled by default except for the opt-in ship regeneration fix. These fixes address selected overflow paths that can become relevant with very large values, particularly in heavily modded games. Ordinary values are computed exactly as before; results change only where the game's own arithmetic would overflow. With the exception of `military_power_display`, they enter the mod's settings checksum when enabled.

The fixes preserve the save format, but changed resource totals, calculations and resulting decisions can be saved normally. They do not enlarge every engine field or repair values already corrupted in a save, and they do not cover every arithmetic operation in Stellaris. Where a result cannot fit its existing storage, the applicable fix limits it to the representable range; paired fleet health totals may instead be scaled together to preserve their ratio.

| Setting | Default | Effect and scope |
|---|---:|---|
| `income_target_arithmetic` | `1` | Uses exact recursive income-target sums and scaling-round counts, including optional scaling plans, then limits values when returning a resource table. It supersedes `fast_income_target` and stops unreachable mixed-sign targets after one scaling round, which changes those formerly nonterminating cases. |
| `income_production_arithmetic` | `1` | Keeps parallel income and category sums exact beyond int64 until their production passes are combined. This covers the production additions and the associated reads, resets and drains. From 0.4.2 an addition that fits runs as the game's own instruction would, so the month start's pass costs about what the game's does (it was 0.4–0.6 s). |
| `income_forecast_arithmetic` | `1` | Protects forecast calculations for income plus projected production minus upkeep, along with differences between forecast targets. It does not replace `income_production_arithmetic`. |
| `resource_amount_rounding` | `1` | Prevents whole-unit amounts passed into resource addition and related situations from wrapping at the signed 32-bit boundary, such as amounts above 2,147,483,647. It preserves normal resource caps and fractional truncation, but does not by itself protect later additions, conversions or income calculations. |
| `fixed_point_conversion` | `1` | Prevents narrowing to 32 bits in the binary-to-decimal fixed-point conversion helper and the fleet/technology conversions used for base diplomatic weight. It preserves fractional rounding and limits results at the signed 64-bit boundary, without covering later weight multipliers or every display conversion. |
| `fleet_power_arithmetic` | `1` | Protects fleet-power sums, health-weighted power calculations and country totals, together with ship-power calculations, damage/component inputs and relevant ship-design caches. Results are limited when written back to the game's existing fields. |
| `resource_multiplication` | `1` | Protects signed fixed-point multiplication through `CResourceTable::MultResource`, limiting the result after division. It does not cover separate inlined economic calculations or stockpile additions. |
| `stockpile_arithmetic` | `1` | Protects single and batch stockpile additions/removals and resource conversion before the game's normal capacity handling. It also covers whole-unit rounding and removal at the signed 64-bit minimum. Changes for resources outside the stockpile table are skipped and counted. After a batch arithmetic fault, slot checks remain active; a batch with an invalid slot, or whose check faults, is skipped as a whole. |
| `military_power_display` | `1` | Keeps large military-power values in the game's 64-bit abbreviated-number formatting path while retaining ordinary formatting, boss labels and colors. This changes the display only, does not correct the underlying power calculation, and is excluded from the settings checksum. |
| `diplomatic_weight_arithmetic` | `1` | Protects base and final diplomatic weight, component/modifier totals, economic and technology scores, job weights and favor loans. It also covers vote sums, federation decisions and affected tooltip values, while retaining the game's final nonnegative limit. This option also installs the shared `fixed_point_conversion` fix even if that separate switch is `0`. |
| `fleet_stat_arithmetic` | `1` | Protects maximum hull, armor and shield calculations and their fleet totals. When current and maximum totals cannot both fit, it scales the pair together to preserve the health ratio; ordinary totals retain their original values. |
| `ship_regen_overflow` | `0` | Caps hull, armor or shields at their maximum when a positive regeneration or repair addition would overflow. An overflow can otherwise leave the ship at one hit point. |

## Bug fixes — `[bugfixes]`

All four fixes default to on when an INI is present. Installed fixes enter the multiplayer checksum.

| Setting | Default | Effect |
|---|---:|---|
| `keep_job_limits_on_load` | `1` | Preserves saved job limits after loading, including disabled jobs added by governor bonuses. |
| `total_war_shared_occupation` | `1` | Checks daily for enemy planets still occupied after joint total-war captures. Gives them to the starbase owner if that country is in the war, otherwise to the planet occupier. |
| `script_math_remainder` | `1` | Makes `@[ x % 0 ]` return zero and handles the minimum signed value modulo `-1`. |
| `remove_all_districts_guard` | `1` | Handles `remove_all_districts = yes` safely when a colony has no districts. |

The script guards read a saved value from `[numeric_fixes]` if their new entry is absent. Their
lines in the supplied INI are commented out so an update preserves any saved values. Uncomment
either line under `[bugfixes]` to set it explicitly.

## Script storage — `[script_storage]`

Script storage lets mods retain numbers and recorded script in files under `sefdata` beside the game executable. Enabling the service alone does not change gameplay; a mod must use its commands. See [Script storage and included mods](script-storage.md) for usage and persistence details.

| Setting | Default | Effect |
|---|---:|---|
| `enabled` | `1` | Enables the `log = "@sef:..."` storage commands, including a global store shared by games and a store associated with each save. Set it to `0` to disable the service. |
| `multiplayer` | `0` | Enables experimental distribution of the host's stores to clients when a multiplayer game starts or a player joins. It requires storage to be enabled, and every player needs the same DLL and setting. Only the host persists data, while clients use temporary copies; recorded-script `run` commands remain disabled. |

Multiplayer storage has not been tested in a multiplayer game. Its implementation limits combined snapshots to 1 MB and sends a storage-disable message when that limit is exceeded. Host migration, localized recordings and concurrent script writes are not supported. Setting `multiplayer=1` also enters the settings checksum when storage is enabled.

## AI behavior — `[ai_fixes]`

The standard AI fixes are enabled in the supplied INI. The experimental options and the separate
multi-build switch are opt-in. These settings preserve the save format, and their effects on play
can appear in subsequent saves. Enabled options enter the settings checksum by default.

| Setting | Default | Effect |
|---|---:|---|
| `build_plan_keep` | `1` | Keeps a planet build plan until the AI replaces it the following month, rather than discarding it after the first weekly pass. Items whose planets are unavailable or already building something move to the end so other items can be attempted. |
| `build_plan_multi_build` | `0` | Lets the AI's weekly build plan continue after a building or zone order, with at most one order per colony per week. |
| `build_plan_skip_unaffordable` | `1` | Lets the weekly build-plan pass continue after an item it cannot order, including an unaffordable item. This can make the AI buy cheaper items instead of saving for the highest-priority one. |
| `opportunist_wars` | `1` | Makes opportunist AI empires account for a prospective target's existing enemies when considering war, adding half those enemies' fleet power to the AI's side of the comparison. |
| `war_distance_slope` | `1` | Applies the war-declaration distance penalty per jump beyond the configured threshold, instead of calculating it from the whole distance and immediately reaching the minimum score with the normal defines. |
| `war_plan_check` | `1` | Checks the game's declaration rules before preparing for war and while a war plan is active. Cancelling an invalid plan requests a military-strategy refresh so local hostiles can become targets again. |
| `boss_threat_floor` | `1` | Uses a hostile boss's cached fleet power when it exceeds the game's `BOSS_MILITARY_POWER` estimate, so a stronger boss is not treated as having only that fixed amount of power. |
| `truce_war_divisor` | `0` | Sets the divisor applied to the AI's chance of preparing for war when it has a truce with any country. `0` keeps the game's define; a positive integer overrides it. `4` matches the unmodified define, lower positive values weaken the penalty, and `1` removes this division penalty without removing truce rules. |
| `expansion_refresh_monthly` | `1` | Keeps the AI's colonisation and expansion-related target lists on a monthly refresh throughout the game, instead of switching to yearly refreshes after the initial period. The affected data also includes exploration, stations, outposts and terraforming. |
| `ai_schedule_from_date` | `1` | Ties weekly, monthly and yearly AI updates to the game date and country ID, preventing their schedule from shifting whenever a save is loaded. |
| `ai_random_from_save` | `1` | Restores the AI's saved random stream without requiring the `-loadrandomseed` launch option, instead of restarting it at the country ID. This is specific to the AI's stream and does not independently restore every random generator in the game. |
| `colonizer_idle_days` | `180` | After an AI colony ship has been idle for this many game days, it stops blocking construction of another colony ship. `0` keeps the game's behavior. The normal ship/queued-ship cap relative to available targets remains, but additional idle ships can accumulate. |
| `constructor_idle_days` | `60` | After this many game days without finding work, an AI construction ship searches with half the normal distance penalty; after twice that time, it searches with no distance penalty. It still considers only targets on the AI's existing lists. `0` keeps the game's behavior. |
| `unassigned_fleets_all` | `1` | Lets the AI's weekly pass over military fleets with no task reach all of them. The game stops that pass at the first fleet with no ships or no system, such as a science ship in an astral rift, so the fleets after it are not repaired, merged or grouped, sometimes for months. |
| `survey_blacklist_monthly` | `1` | Clears the list of systems that AI science ships could not survey each month instead of each year, allowing previously blocked systems to be reconsidered sooner. It applies to all listed systems, whether or not the AI has current intel. |
| `navy_count_queued_new_ships` | `1` | Ships in an AI's construction queue count toward what it wants of their size even before it owns one. The game counts them only from the first finished ship, so an AI orders its first titan, colossus or battleships again while the first are still being built. |
| `leave_war_enemy_claims` | `1` | An AI's wish to leave a war counts the enemy's claims on its systems, as the comment of `LEAVE_WAR_DESIRE_PER_ENEMY_CLAIM` says. The game counts the AI's own claims on the enemy instead, so an AI that claimed the enemy's systems wants out of the war (7 claims are enough) and is cheap to buy out of it, while the enemy's claims on its systems don't count. |
| `rival_priority_to_neutral` | `1` | When an AI's roll drops its *Make rival* priority towards an empire, the priority becomes *Neutrality*. The game makes it *Make friend*, so a failed keep roll turns a rivalry straight into a wish for friendship. A later roll can still pick *Make friend*. |
| `ai_design_random_sections` | `0` | When an AI designs a ship, its sections are picked at random, as the code intends; the game uses a fixed seed, so every AI design of a size and role gets the same sections. **Experimental:** in one 4.6.1 test the game paused itself a few days in with it on, for a reason not yet found. |
| `housing_need_minus_idle` | `1` | Discounts idle pops when the AI computes a colony's housing need for its build plan, leaving more room for job-creating construction. |
| `planet_automation` | `0` | Experimental. Lets regular AI empires use the game's colony automation alongside their build plans. Colony automation flags are saved. |
| `economic_governor` | `0` | Experimental. Steers AI research, traditions, perks, colony designations, workforce, construction and upkeep budgets using reserves, production and colony needs. |

## Galaxy — `[galaxy]`

Both settings default to `0`. They change simulation results and enter the settings checksum when enabled.

| Setting | Default | Effect |
|---|---:|---|
| `spawn_lane_clearance` | `0` | For a system created by `spawn_system` (not `move_system`), connects its hyperlane to the nearest possible system whose lane crosses no other lane and passes no other system within this many map units (`1`–`1000`; `3` is a suggested start). The game's choice stays when it is already clear or when no possible system is. Where the system goes and every random draw stay the game's, and lanes added with `add_hyperlane` are not changed. |
| `fast_hyperlane_distances` | `0` | Brings the table of hyperlane distances between every two systems up to date instead of rebuilding it, whenever the galaxy has only grown since the last rebuild, as after `spawn_system`. Any other change, such as a removed lane or a loaded game, uses the game's own rebuild. Where two paths are within a few millionths of a map unit, the game's search can settle on either. |

## Empire quotas — `[empire_quotas]`

On 4.6.2, quotas apply to randomly generated empires in a new galaxy. The game falls back to
its own choices if it cannot satisfy an empire's rule. Fixed empires and those spawned by origins
are outside the quotas.

Open **Empire Quotas** next to Advanced Settings to add, edit, or remove rules. Changes are saved
to the INI immediately. Adding the first quota enables the rules. A multiplayer host edits the
rules and clients can view the host's list. The lobby tab requires active quotas or another
result-changing setting at startup. Each player needs the same quota protocol. The host's rules
are sent to the lobby and local rule lists can differ.

| Setting | Default | Effect |
|---|---:|---|
| `enabled` | `0` | Applies the configured rules when generating a new galaxy. |
| `include_player` | `1` | Includes the player's empire when it is randomly generated. |
| `setup_tab` | `1` | Adds the Empire Quotas editor to single-player setup and to compatible multiplayer lobbies. |
| `rule1`, `rule2`, … | unset | One rule per line. Use `min=N`, `max=N` or `percent=P` with ethics, authority, civics, origin, species class or nomad criteria. |

```ini
[empire_quotas]
enabled=1
include_player=0
rule1=name=gestalt percent=34 ethics=ethic_gestalt_consciousness
rule2=name=lithoid min=1 species_class=LITHOID origin=origin_subterranean
```

Use comma-separated values. `ethics` and `civics` require every listed key, while `ethics_any`
and `civics_any` require at least one. `authority`, `origin` and `species_class` accept one of the
listed values. Use `not_ethics`, `not_authority`, `not_civics`, `not_origin` or
`not_species_class` for exclusions and `nomadic=yes` or `nomadic=no` to restrict by nomad status.

## Gameplay — `[gameplay]`

Every setting here defaults to `0`. They change how the game plays, so each one that is on enters the settings checksum. None writes anything into saves: set it back to `0` and the game's behavior returns.

| Setting | Default | Effect |
|---|---:|---|
| `disable_empire_focus` | `0` | Empire focus cards are never achieved, so they give no focus progress or rewards. The cards stay on screen and can be dismissed. The daily check of every empire's cards (0.5–2.5% of a late-game day, mostly the Improve Relations card) is skipped. |
| `multiplicative_modifiers` | `0` | The keys in `multiplicative_modifier_keys` multiply their sources instead of adding them: −50% and −50% make −75% instead of −100%, and +20% and +20% make +44%. Stacked reductions approach zero without reaching it. Non-percentage and `*_add` keys are skipped even if a wildcard pattern matches them. Where the game adds several keys together, each key is a product but the keys still add up; a few source groups (a starbase's ship modifiers, a system's job and building modifiers, federation perks) add up among themselves first. Tooltips list each source; the totals are the products. Not yet tested in the game. |
| `multiplicative_modifier_keys` | `*empire_size*_mult, *_upkeep_mult` | Comma-separated modifier keys for `multiplicative_modifiers`; `*` matches any text. Read at startup. |
| `modifier_cascade_gate` | `0` | When a country-wide or relay-network modifier node is invalidated, rebuilds it at once and skips cascading to its planets, pops, fleets and ships when its contents did not change (about 90% of invalidations). Roughly halves daily modifier flush work, but a child whose inputs changed without its own invalidation waits for its next one. |
| `stockpile_decay` | `0` | Stockpiles may exceed their cap. Whatever goes above is added in full, but the part above the cap decays daily and is gone by the 30th, so it can't be carried into the next month. Resources without a cap are unaffected. With it set back to `0`, the excess is cut to the cap on the next change. Run headless; not yet played with the interface. |
| `stockpile_decay_strength` | `100` | How much faster a larger excess decays, in percent (`0`–`10000`). At `100` an excess 29 times the cap keeps half the share a small one does on the 1st; `0` makes every excess decay evenly to the 30th. |
| `stockpile_decay_sell` | `1` | 4.6.2+, with `stockpile_decay` on: what decays each day is sold on the market for empires with the Sell surplus policy, through the game's own seller (its prices, whole units, never the market currency; nothing is paid while the market currency is at its cap). `0`: the excess decays unsold. |

## Achievements — `[achievements]`

| Setting | Default | Effect |
|---|---:|---|
| `allow_modded` | `0` | Achievements can be earned with mods that change the checksum, and with this DLL's checksum settings. At startup the game compares its files' checksum with the vanilla one; this makes its achievement check read "unmodified". The checksum itself is not changed: the main menu still reports it modified and multiplayer compares the real one. Single player, no console cheats and Ironman (where an achievement asks for it) still apply. Changes no results and is not in the settings checksum. Not yet tested in the game. |

## Fleet automation — `[fleet_automation]`

New toggles in the game's fleet automation settings (the gears beside a fleet's **Automate** button), Stellaris 4.6.0 and later. They start unchecked on each fleet; the game keeps them with the fleet's other automation choices, in saves and as a fleet group's default. Their labels are English unless the optional `sef_fleet_automation_text` launcher mod is enabled, which also moves the detailed toggles into an **Options** panel with **Apply to all**. Settings that are on, and a hash of the lists below, enter the settings checksum.

| Setting | Default | Effect |
|---|---:|---|
| `science_options` | `1` | Science ships get **Anomalies inside our borders first**, **Easier anomalies first** (lowest level first) and **Skip dangerous dig sites**. |
| `dangerous_dig_sites` | `rubricator_digsite, broken_world_digsite` | Dig-site types (`common/archaeological_site_types`) that **Skip dangerous dig sites** avoids. Enabled mods can add more in `sef/dangerous_dig_sites.txt` (keys separated by commas or lines, `#` starts a comment). |
| `military` | `1` | Military fleets get the **Automate** button with the game's **Special projects** toggle, a **Clear** toggle per category below and **Reclaim occupied systems**. A fleet attacks hostiles of the checked categories in the nearest system we own, or goes to the nearest system we own whose starbase another country occupies, only where it is strong enough and not past a system holding enemies it could not beat. |
| `hostile_power_percent` | `150` | How strong a fleet must be relative to what it would fight, in percent of military power. The same ratio marks the systems on the way it avoids. |
| `types_amoebas`, `types_crystals`, `types_drones`, `types_tiyanki`, `types_clouds`, `types_other_fauna`, `types_leviathans`, `types_pirates`, `types_marauders` | see the INI | Country types (`common/country_types`) of each **Clear** category. Hostile countries of no listed type, and every country we are at war with, are "hostile empires". Mods can add types in `sef/hostile_types.txt` with lines such as `other_fauna = my_space_whale`. |
| `army` | `1` | Army fleets get the **Automate** button with **Reclaim our planets** and **Invade enemy planets**. The fleet lands on the nearest planet an enemy controls where its armies win by the game's own check (the one the aggressive stance uses), no enemy fleet is present and no enemy holds the starbase. **Split between planets** splits it across a system's planets and merges it back when the fighting is over. |

## Headless mode — `[headless]`

For benchmarks and long unattended runs. With `enabled=1`, a loaded game skips most rendering and skips waiting for vsync or the frame cap. The main menu and loading screens draw as usual.

| Setting | Default | Effect |
|---|---:|---|
| `enabled` | `0` | Turns headless mode on. |
| `draw_every_seconds` | `5` | Draws a frame at this interval in wall-clock seconds to curb memory growth in long runs. `0` skips all loaded-game frames. |
| `hide_window` | `1` | With `enabled=1`, keeps the game's windows hidden. |
| `device` | empty | With `enabled=1`, `warp` creates the Direct3D 11 device on Windows' CPU renderer, so the game needs no GPU; loading is slower. |
| `sound` | `0` | With `enabled=1`, `0` runs without an audio device. |
| `status_seconds` | `5` | With `enabled=1`, writes a status line (date, days per second, speed, fleets, ships, memory) to the log this often once a save is loaded. `0` writes none. |
| `console` | `1` | With `enabled=1`, also shows the status lines in a console window. Closing that window ends the game at once, without saving. |
| `run_speed` | `0` | With `enabled=1`, `1`–`5` sets that game speed and unpauses each save once it has loaded. Single player only. |
| `affinity` | empty | Logical processors the game may run on, such as `0-7`, `0-3,8-11` or a mask like `0xFF`. Applies with or without `enabled=1`, and the game sizes its worker threads for those processors. |
| `threads` | `0` | The game's usable thread count. `0` counts the processors above, or the whole machine. |

## Diagnostics — `[diagnostics]`

`ai_fleet_country` and `ai_fleet_system` work together to trace one AI empire's fleet decisions for one system. Use decimal IDs from the save; leaving either setting at `-1` disables the trace.

| Setting | Default | Effect |
|---|---:|---|
| `ai_fleet_country` | `-1` | Selects the country whose military planning is traced. |
| `ai_fleet_system` | `-1` | Selects the system to trace, including target discovery, required fleet power and fleet assignment. |
| `spawn_trace` | `0` | Writes one line per system `spawn_system` creates, showing where its time went and whether its lane crosses others. The console command `sef_spawn test` measures the same without it. |
| `hyperlane_distances_verify` | `0` | With `fast_hyperlane_distances=1`, also runs the game's own rebuild every time, logs any pairs that differ and keeps the game's table. As slow as the game. |
| `frame_probe`, `frame_probe_effect_tick` | `0` | Measurements for development builds only (`build.bat dev`). |
| `modifier_rebuild_causes` | `0` | Logs what started modifier graph rebuilds. |
| `modifier_rebuild_causes_days` | `30` | Game-day interval between summaries. |
| `modifier_rebuild_causes_detail` | `64` | Minimum nodes marked by a cascade before its call chain is logged. |

The output is written to `stellaris-engine-fixes.log` beside the DLL. See [Development and diagnostics](development.md) for log levels, formatting and benchmark commands.

## Multiplayer checksum — `[multiplayer]`

The Empire Quotas host lobby was exercised on Steam 4.6.2. Synchronization with a second player
and live campaigns with matching settings remain unverified.

| Setting | Default | Effect |
|---|---:|---|
| `settings_in_checksum` | `1` | Adds enabled gameplay-changing settings to the game's checksum at startup. `0` leaves the checksum unchanged by this mechanism even when those settings differ, removing the intended compatibility check. |

The fingerprint includes enabled `[bugfixes]` that installed and settings in `[numeric_fixes]`, `[ai_fixes]`, `[galaxy]`, `[gameplay]` and `[fleet_automation]` (with a hash of its lists), except the display-only `military_power_display`. It records the empire quota protocol for compatible lobbies. The host distributes the rules separately. With script storage enabled, `[script_storage] multiplayer=1` enters the checksum. Unknown nonzero keys in the two fixes sections are included as well, so avoid leaving unused experimental settings there. With none of the included settings enabled, this mechanism does not change the game's checksum.

The checksum records configured settings rather than proving that every requested hook installed successfully. Check the startup log for failures, particularly after a game update. Different settings are intended to prevent players from joining the same game, but this behavior and live synchronization still need multiplayer testing.

With the supplied INI the AI, numeric and fleet automation settings are on, so the checksum differs from the vanilla game's and players without the same settings can't join. A changed checksum turns achievements off unless `[achievements] allow_modded=1`, which has not been verified in a live game. An unchanged checksum is likewise not a guarantee of achievement compatibility.

## Logs — `[logging]`

| Setting | Default | Effect |
|---|---:|---|
| `keep_logs` | `1` | Each launch starts a new `stellaris-engine-fixes.log` and first moves the previous one to `sefdata\logs\` in the game folder, named after when it was last written (UTC). `0` overwrites the previous log. |
| `old_logs_limit` | `10` | With `keep_logs=1`, how many old logs `sefdata\logs\` keeps; the oldest are deleted at launch. `0` keeps all. |

## Crash reporting — `[crash_reporting]`

| Setting | Default | Effect |
|---|---:|---|
| `github_reporter` | `1` | With `sef-crash-reporter.exe` beside `winmm.dll`, offers to open a GitHub issue draft after the game writes its local crash files. You review and submit the issue yourself. `0` or a missing helper uses the game's own crash reporter. |

The v0.4.5 updater installs the helper automatically when a release includes it. Replace an earlier `sef-updater.exe` with the v0.4.5 copy before updating. If the earlier updater already installed v0.4.5, copy the crash reporter from the ZIP as well.

## Updates — `[updates]`

| Setting | Default | Effect |
|---|---:|---|
| `check_on_startup` | `1` | When `sef-updater.exe` is installed beside the DLL, checks the latest stable GitHub release at startup and offers it if it supports this copy of `stellaris.exe`. Beta pre-releases (`vX.Y.Z-beta.N`) are never offered automatically when your installed mod already supports your Stellaris build; if your Stellaris build is unsupported and no newer stable release supports it, a compatible newer beta is offered with an explicit warning that it is untested and may break. Installation asks first and happens after Stellaris exits. `0` disables the check. |

Return to the [README](../README.md) for installation, the feature overview and included mods.
