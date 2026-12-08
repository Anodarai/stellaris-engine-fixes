# Live performance A/B benchmarks

The runner benchmarks the current WinMM build of Stellaris Engine Fixes on Windows. It starts
a fresh game for every arm, loads a fixed save, runs at speed 5, measures an exact date range,
and closes the process before the next launch. It repeats A/B in alternating order for each
setting and save. See [the fixture list](saves/README.md) for the four tracked save names and windows.

## Run saves headless

Use `headless.py` to start Stellaris once, run each save for an exact number of **game days** at
the fastest speed without drawing anything, and close the game. Give it one or more local,
single-player, non-Ironman save paths in the desired order. Repeat a path to reload the original
save. For example, from the repository root:

```powershell
python tools\bench\headless.py --game-dir 'D:\Games\Stellaris' --profile-template "$env:USERPROFILE\Documents\Paradox Interactive\Stellaris" --days 90 --warmup-days 3 tools\bench\saves\earlyGame.sav tools\bench\saves\lateGame.sav
```

Close any running game first. For modded saves, pass `--profile-template <profile-folder>` with
their active mod descriptors, DLC and notification settings; it is only read. All saves in a
queue share one playset and one SEF configuration. The default warm-up is zero, so `--days 90`
advances exactly 90 days from each save. Adding three warm-up days advances 93 and measures the
final 90.

For checkpoint fixtures, pass one starting save, `--until YYYY.MM.DD`, and a `--checkpoint YYYY.MM.DD`
for each save date in increasing order. Add `--observe` to hand the played empire to the AI first
(the console's `observe`). For example, `--until 2450.01.01 --checkpoint 2300.01.01 --checkpoint 2350.01.01
--checkpoint 2400.01.01 --checkpoint 2450.01.01` produces four saves from the same playthrough.
The runner pauses at each checkpoint and verifies the native `.sav` archive before resuming.
It keeps each verified save in the output folder's `checkpoints` directory as soon as it is ready.
For multi-hour runs, raise the default 1,800-second limit with `--run-timeout`.

The game starts on a private Windows desktop with SEF's `[headless]` mode on
([re/headless.md](../../re/headless.md)): in a loaded game nothing is drawn or presented, frames
don't wait for vsync or a frame cap, its windows stay hidden, and it has no sound. The main menu and load screens
still draw, so the game still needs a working Direct3D 11 device.

| Option | Effect |
|---|---|
| `--draw` | the normal, drawing game (`[headless] enabled=0`), for comparisons |
| `--affinity 0-5` | run on these logical processors (`0-3,8` or a mask `0xFF` also work); the game's worker threads are sized for them |
| `--threads N` | the game's "usable threads" (N - 1 workers, at least 3) instead of the count for those processors |
| `--sound` | keep the game's sound (headless runs have no audio device by default) |
| `--warp` | create the Direct3D 11 device on WARP, the CPU renderer |
| `--show-window` | leave the (frozen) window shown |
| `--dump-gamestate` | after each run, write the game state as text (`dump_sef_run<n>.sav.txt` in the run folder) |
| `--script-profiler` | run the game's `script_profiler` over the measured days; the run folder gets `game-script_profiling.log` and `game-script_profiling_summary.log` (`tools/script_profile.py` ranks them). It roughly doubles ms/day |

`compare_dumps.py a.sav.txt b.sav.txt` compares two dumps. The game is not reproducible from a save
on several threads (re/ai.md 2.7), so compare dumps from runs with `--affinity 2` (one processor).
The runner checks the game log for the settings it asked for.

While a save runs, the terminal shows the game's status every 5 seconds, overwritten in place.
The status includes the real-time UTC timestamp, game date, days per second, speed or paused,
live fleets and ships, and memory. The mod logs these as
`status` lines in `stellaris-engine-fixes.log`.

It uses the game's in-session Load action for subsequent saves. Each completed run is written to
`results.json` in the printed output folder, along with its dates, PID, milliseconds per day,
simulation and frame times. The first load includes process startup. Later loads are timed from
the reload request. Peak memory covers the process lifetime. Use the fresh-process A/B runner
below to compare startup costs or independent memory peaks. A pause, failed load or timeout ends
the queue and preserves the completed results. The same `CANCEL` file and installation recovery
procedure below apply to both runners.

On Steam 4.5.4 (Ryzen 7 9800X3D, the modded fixtures, 60 days after 3 warm-up days, two runs
each in one process), headless ran the early save at 71.1 ms per day against 81.9 drawing, and
the late save at 255.4 against 308.2 ms.

## Run

Build `build.bat release` first. Close Stellaris and leave Steam running
for the Steam build. Preview the cases and fixture availability.

```powershell
python tools\bench\run.py --plan
```

Once the named saves are present, run a short pair or the full matrix.

```powershell
python tools\bench\run.py --game-dir 'D:\Games\Stellaris' --case speed.batch_ticks --save earlyGame --pairs 1 --days 10
python tools\bench\run.py --game-dir 'D:\Games\Stellaris'
```

`STELLARIS_DIR` can supply the game directory. Repeat `--case` or `--save` to select a subset.
The default matrix is 16 cases × 4 saves × 2 pairs, or 256 launches. Run the bundle comparison
alone with `--case all --save lateGame`.
`--profile-template` can supply graphics, DLC, notification and alert settings, plus
`mod\*.mod` descriptors for a modded fixture. Keep those files, installed mods, and DLC stable
throughout a suite. The stock benchmark profile uses the game's default graphics settings
and no mods. The executable, DLL, baseline INI and fixture hashes go into `manifest.json`.

## Comparisons

The baseline is the repo's INI or the file passed to `--ini`. The matrix covers the eleven
optimizations in `[speed]` and the five documented allocator settings in `[mimalloc]`.
Verification switches and SEF script storage are off in both arms. The four load-time cases
report launch-to-save-ready time as their primary metric. Both arms also record the
fixed-day simulation, frame breakdown and peak process memory.

Each individual comparison varies one setting. The frame interval is 0 versus 33 ms, the purge delay is
0 versus 10,000 ms, and huge-page reservation is 0 versus 1 GiB by default
(`--huge-pages-gib` sets the second value). The allocator sub-options run with mimalloc
enabled. The large-page toggle uses eager commit in both arms, and the eager-commit
comparison uses ordinary pages. The reservation reports an unavailable arm when Windows
cannot reserve the requested amount. The large-page toggle also reports any failure to
enable large pages. For `fast_income_target`, both arms
disable the numeric fix that supersedes it.

The `all` case runs the full performance bundle. A disables all 16 settings, including
mimalloc. B enables all 16 using the comparison values above, including eager commit,
large pages and the requested huge-page reservation. It reports both wall time per game
day and launch-to-save-ready time. If Windows falls back from huge or large pages, the bundle
reports the fallback alongside the timings. Verification switches stay off in both arms.

## Files and results

Every launch uses a temporary game profile with a fresh copy of the fixture under
`save games\SEF Benchmark`. The runner writes its own `continue_game.json` there and redirects
the game with `userdir.txt`. It temporarily supplies the benchmark DLL and INI in the game
directory and restores the previous files on exit, including after a timeout or Ctrl+C.
The runner sends a close request first. If the game stays open, it terminates only the process
it launched and records the shutdown method. It uses the saved-seed option on both arms.

The default output directory is `build\benchmarks`. Each suite keeps
the test INIs, raw logs and `results.json` with individual runs and paired percentage changes.
Only complete pairs contribute to the comparison. A negative change means the measured
time or memory was lower with B. Run additional pairs when differences are small.
The runner reports a pause, a changed date range, or a failed hook installation as an error
for that arm and continues with the remaining launches.

To stop a running suite, create an empty `CANCEL` file in its output directory. The runner
closes the current benchmark process and restores the installation.

If the runner is interrupted before it can restore the game files, close Stellaris and check
`.sef-bench.lock` in the game folder. It points to `original-game-files` in the suite output.
`files.json` shows which files existed before the suite. Restore those files from the backup,
remove any replacements for entries marked false, then remove the lock.
