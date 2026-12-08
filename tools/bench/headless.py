"""Run one or more Stellaris saves in a single game process, headless by default.

The game starts on a private Windows desktop with SEF's [headless] mode: nothing is drawn or presented
in game and its windows stay hidden (re/headless.md). --draw measures the normal, drawing game instead.
"""

import argparse
import configparser
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from zipfile import BadZipFile

import run


def date_hours(date):
    match = re.fullmatch(r"(\d{1,4})\.(\d{1,2})\.(\d{1,2})", date)
    if not match:
        raise run.BenchError("Use YYYY.MM.DD for game dates")
    year, month, day = map(int, match.groups())
    if not 1 <= month <= 12 or not 1 <= day <= 30:
        raise run.BenchError("Use a Stellaris date with 30 days per month")
    return 43800000 + 24 * (year * 360 + (month - 1) * 30 + day - 1)


def days_until(date, save_hours, warmup_days):
    days = (date_hours(date) - save_hours) // 24 - warmup_days
    if days < 1:
        raise run.BenchError("--until must follow the save date and warm-up")
    return days


def session(args):
    game_dir = args.game_dir or os.environ.get("STELLARIS_DIR")
    if not game_dir:
        raise run.BenchError("Pass --game-dir or set STELLARIS_DIR")
    game = Path(game_dir).resolve()
    for path in [game / "stellaris.exe", args.dll, args.ini, *args.saves]:
        if not path.is_file():
            raise run.BenchError(f"Missing file: {path}")
    if args.profile_template and not args.profile_template.is_dir():
        raise run.BenchError(f"Missing profile template: {args.profile_template}")
    run.require_idle()
    args.output.mkdir(parents=True, exist_ok=True)
    output = Path(tempfile.mkdtemp(prefix="headless-", dir=args.output.resolve()))
    print(f"Benchmark output: {output}", flush=True)
    snapshots = output / "saves"
    snapshots.mkdir()
    jobs = []
    report = {"mode": "headless" if args.headless["enabled"] == "1" else "private_desktop", "headless": args.headless,
              "days": args.days, "warmup_days": args.warmup_days, "observer": args.observe,
              "exe_sha256": run.sha256(game / "stellaris.exe"), "dll_sha256": run.sha256(args.dll),
              "ini_sha256": run.sha256(args.ini), "saves": [], "runs": []}
    for number, source in enumerate(args.saves, 1):
        snapshot = snapshots / f"{number}.sav"
        shutil.copyfile(source, snapshot)
        date, hours = run.read_save(snapshot)
        report["saves"].append({"path": str(source.resolve()), "date": date, "sha256": run.sha256(snapshot)})
        jobs.append((snapshot, hours))
    checkpoints = [date_hours(date) for date in args.checkpoint]
    if args.until is not None:
        args.days = days_until(args.until, jobs[0][1], args.warmup_days)
        report["days"] = args.days
    if checkpoints:
        start = jobs[0][1] + 24 * args.warmup_days
        if sorted(set(checkpoints)) != checkpoints or checkpoints[0] <= start or checkpoints[-1] > start + 24 * args.days:
            raise run.BenchError("Checkpoint dates must be unique, increasing and within the measured days")
        report["checkpoint_dates"] = [run.format_date(hours) for hours in checkpoints]
        report["checkpoints"] = []

    result_file = output / "results.json"

    def persist():
        temp = result_file.with_suffix(".tmp")
        temp.write_text(json.dumps(report, indent=2), encoding="utf-8")
        temp.replace(result_file)

    def record(number, pid, metrics):
        timing = "launch_to_ready_ms" if number == 1 else "reload_to_ready_ms"
        metrics[timing] = metrics.pop("load_ms")
        for key in ("peak_working_set_bytes", "peak_commit_bytes"):
            metrics["process_" + key] = metrics.pop(key)
        report["runs"].append({"run": number, "save": str(args.saves[number - 1]), "pid": pid, **metrics})
        persist()
        run.clear_status()
        print(f"{number}. {args.saves[number - 1].name}  {metrics['first_date']} to {metrics['last_date']}, "
              f"{metrics['ms_per_day']:.1f} ms/day, {timing}={metrics[timing]}", flush=True)
        if "gamestate_dump" in metrics:
            print(f"   gamestate: {metrics['gamestate_dump']}", flush=True)

    def record_checkpoint(date, path):
        report["checkpoints"].append({"date": date, "path": str(path), "sha256": run.sha256(path)})
        persist()
        run.clear_status()
        print(f"Checkpoint {date}: {path}", flush=True)

    persist()
    try:
        with run.benchmark_install(game, output, args.dll):
            save, hours = jobs[0]
            run.run_trial(args, game, output / "session", save, report["saves"][0]["date"], hours,
                          args.warmup_days, args.days, None, None, next_saves=jobs[1:], on_result=record,
                          checkpoints=checkpoints, on_checkpoint=record_checkpoint)
    except (Exception, KeyboardInterrupt) as exc:
        report.update(status="failed", error=str(exc) or type(exc).__name__)
        raise
    else:
        report["status"] = "ok"
    finally:
        run.clear_status()
        persist()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    run.add_launch_arguments(parser)
    length = parser.add_mutually_exclusive_group(required=True)
    length.add_argument("--days", type=int, help="game days to measure for each save (1..3600)")
    length.add_argument("--until", help="stop one save at this exact game date (YYYY.MM.DD)")
    parser.add_argument("--warmup-days", type=int, default=0, help="extra game days before measuring (0..360)")
    parser.add_argument("--draw", action="store_true", help="the normal game: draw every frame ([headless] off)")
    parser.add_argument("--show-window", action="store_true", help="headless, but leave the game's window shown")
    parser.add_argument("--sound", action="store_true", help="headless, but keep the game's sound")
    parser.add_argument("--warp", action="store_true", help="create the Direct3D 11 device on WARP (CPU)")
    parser.add_argument("--affinity", default="", help="logical processors, like 0-7 or 0-3,8 or 0xFF")
    parser.add_argument("--threads", type=int, default=0, help="the game's usable threads (0: from the processors)")
    parser.add_argument("--dump-gamestate", action="store_true",
                        help="write the game state as text after each run (debug_dumpgamestate), for comparisons")
    parser.add_argument("--observe", action="store_true", help="enter and verify observer mode before unpausing")
    parser.add_argument("--script-profiler", action="store_true",
                        help="run the game's script profiler over the measured days; the run folder gets "
                             "game-script_profiling.log and game-script_profiling_summary.log")
    parser.add_argument("--checkpoint", action="append", default=[], metavar="YYYY.MM.DD",
                        help="write a loadable checkpoint at this date (repeat with --until)")
    parser.add_argument("saves", type=Path, nargs="+", help="ordered .sav paths, including repeats")
    args = parser.parse_args()
    if not 0 <= args.threads <= 64:
        parser.error("Use 0..64 threads")
    args.headless = {"enabled": "0" if args.draw else "1", "hide_window": "0" if args.show_window else "1",
                     "device": "warp" if args.warp else "", "sound": "1" if args.sound else "0", "affinity": args.affinity, "threads": str(args.threads),
                     # No console: it would open on the runner's private desktop, unseen. The status
                     # lines reach this terminal through the log; AutoBench drives the speed.
                     "console": "0", "run_speed": "0"}
    if os.name != "nt":
        parser.error("Live benchmarking requires Windows")
    if ((args.days is not None and not 1 <= args.days <= 3600) or not 0 <= args.warmup_days <= 360 or len(args.saves) > 1000):
        parser.error("Use 1..3600 days, 0..360 warm-up days and at most 1000 saves")
    if args.until is not None and len(args.saves) != 1:
        parser.error("--until accepts one save")
    if args.checkpoint and (args.until is None or len(args.checkpoint) > 1000):
        parser.error("Use --until and at most 1000 checkpoint dates")
    if min(args.load_timeout, args.run_timeout, args.quit_timeout) < 1:
        parser.error("Timeouts must be positive")
    try:
        session(args)
    except (run.BenchError, OSError, ValueError, KeyError, BadZipFile, configparser.Error, subprocess.SubprocessError) as exc:
        parser.exit(1, f"Benchmark failed: {exc}\n")


if __name__ == "__main__":
    sys.exit(main())
