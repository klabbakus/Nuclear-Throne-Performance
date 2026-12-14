#!/usr/bin/env python3
"""Compare vanilla and patched performance or diagnose spikes in one optimized desert run."""
import argparse
from bisect import bisect_right
from collections import Counter
import csv
from dataclasses import dataclass
import os
from pathlib import Path
import statistics
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent
SCENARIOS = {
    "explosions": ("EXPLO_DONE", 260),
    "l30_desert": ("DESERT_DONE", 540),
    "l30_harsh": ("HARSH_DONE", 260),
    "throne2_extreme": ("T2X_DONE", 300),
    "dugout_extreme": ("DUGX_DONE", 320),
}


@dataclass
class Result:
    mean: float
    p95: float
    slow: int
    window: range
    setup: tuple = ()


def desert_window(log, frames, times=None):
    """Exclude the frame containing setup. Include the frame with the last tick."""
    current = 0
    events = []
    for line in log.splitlines():
        if line.startswith("[nt_frame] "):
            fid = int(line.split()[1])
            if fid != current:
                raise ValueError("nonconsecutive swap markers")
            current += 1
        if line.startswith("[DESERT] "):
            _, tag, *args = line.split()
            if tag in {"GENERATE", "BEGIN", "LEG", "DESERT_DONE"}:
                state = dict(pair.split("=", 1) for pair in args)
                if state.get("blood", "").lower() not in ("1", "true"):
                    raise ValueError(f"Crown of Blood missing at {tag}")
                events.append((tag, current, state))
    if current != frames or [e[0] for e in events] != ["GENERATE", "BEGIN"] + ["LEG"] * 6 + ["DESERT_DONE"]:
        if "Pause event has been registered" in log:
            raise ValueError("incomplete desert route after a pause event, keep the game focused")
        raise ValueError("missing frame markers or incomplete desert route")
    events = events[1:]  # Only BEGIN through DESERT_DONE define the gameplay window.
    ticks = [int(e[2]["tick"]) for e in events]
    if ticks != [0, 60, 120, 180, 240, 300, 360, 360]:
        raise ValueError("unexpected desert tick sequence")
    for _, _, state in events:
        if state["area"] != "1-2" or int(state["loop"]) != 30 or int(state["sites"]) != 6:
            raise ValueError("left 1-2 L30 or missing encounter sites")
        if any(state[key].lower() not in ("1", "true") for key in ("laser", "scarier")):
            raise ValueError("Laser Brain or Scarier Face missing")
    start = events[0][2]
    end = events[-1][2]
    shots = [int(e[2]["shots"]) for e in events]
    kills = int(end["kills"])
    print(f"  Super Plasma Cannon shots {shots[-1]}, kill counter increased by {kills} "
          "(Crown of Blood + Laser Brain + Scarier Face)")
    if (shots[0] != 0 or shots[-1] != shots[-2] or shots[-1] < 10
            or any(not 0 <= b - a <= 2 for a, b in zip(shots, shots[1:]))):
        raise ValueError("expected at least 10 confirmed shots and at most two per site")
    if int(start["kills"]) != 0 or kills <= 0:
        raise ValueError("no increase in the kill counter during the route")
    if (int(start["floor"]) <= 10 or int(start["walls"]) <= 0 or int(start["enemies"]) <= 0
            or int(start["gold"]) <= 0 or int(start["gold"]) != int(start["added"]) + int(start["native"])):
        raise ValueError("invalid level or Golden Scorpion population")
    window = range(events[0][1] + 1, events[-1][1] + 1)
    if not window or window.stop > frames:
        raise ValueError("desert markers outside captured frames")
    print(f"  1-2 L30, hard {start['hard']}, layout {start['layout']}, {start['enemies']} enemies, "
          f"GoldScorpions {start['native']} generated + {start['added']} added, peak projectiles {end['peak']}")
    if int(end["peak"]) == 0:
        raise ValueError("no projectiles observed during encounters")
    legs = [range(a[1] + 1, b[1] + 1) for a, b in zip(events, events[1:7])]
    if any(len(leg) != 60 for leg in legs) or events[-2][1] != events[-1][1]:
        raise ValueError("expected 60 frames per desert encounter, check for pauses or skipped frames")
    if times is not None:
        means = [statistics.mean(times[i] for i in leg) for leg in legs]
        print("  Mean ms at sites 1–6: " + ", ".join(f"{m:.2f}" for m in means))
        print("  Golden Scorpions at each leg end: " + ", ".join(e[2]["gold"] for e in events[1:7]))
    setup = tuple(start[k] for k in ("seed", "hard", "layout", "floor", "walls", "enemies", "gold", "native"))
    setup += tuple(shots)
    return window, setup


def report_grid(folder, window):
    with (folder / "grid.csv").open() as f:
        rows = [r for r in csv.DictReader(f) if int(r["frame"]) in window]
    if [int(r["frame"]) for r in rows] != list(window):
        raise ValueError("incomplete grid counters")
    totals = {key: sum(int(r[key]) for r in rows) for key in rows[0]}
    print("  Bounds updates {reinserts:,}, unchanged {unchanged:,}, moved within cells {same_cells:,}, "
          "direct patch bbox calls {patch_bbox_calls:,}".format(**totals))
    print("  Searches {queries:,}, candidates {candidates:,}, duplicates {duplicates:,}, "
          "large-list visits {large_candidates:,}, emitted pairs {pairs:,}".format(**totals))
    if "eb2_calls" in totals:
        print("  Skipped {eb2_skips:,}/{eb2_calls:,} EnemyBullet2 hits and "
              "{contact_skips:,}/{contact_calls:,} directional enemy contacts".format(**totals))
    if "contact_moves" in totals:
        delegated = totals["contact_calls"] - totals["contact_skips"] - totals["contact_moves"]
        print(f"  Optimized movement {totals['contact_moves']:,}, original enemy handler {delegated:,}")
    if "alarm_checked" in totals:
        print("  Alarm predictions checked {alarm_checked:,}, optimized instances {alarm_scanned:,}, "
              "timer writes {alarm_writes:,}".format(**totals))
    if "step_checked" in totals:
        print("  Step list checks {step_checked:,}, reused decisions {step_reused:,}, "
              "dense bounds rebuilt {dense_rebuilt:,}, passed {dense_passed:,}/{dense_tested:,}".format(**totals))


def report_samples(folder, slow_frames):
    """Use the supplied Linux build's symbol ranges and nt_prof.c Sample layout."""
    path = folder / "samples.bin"
    if not path.exists():
        return
    total = sleep = bbox = 0
    for frame, ip, *rest in struct.iter_unpack("<I4xQ8QBB6x", path.read_bytes()):
        if frame not in slow_frames:
            continue
        total += 1
        stack = rest[:rest[8]]
        sleep += 0xd65b90 <= ip < 0xd665f5 or 0xd65b90 in stack
        bbox += 0x210c1c0 <= ip < 0x210cb24 or 0x210c1c0 in stack
    if total:
        print(f"  Slow-frame samples {total:,}, Sleep {sleep/total:.1%}, bbox {bbox/total:.1%} (inclusive)")


def save_patch_symbols(folder):
    """Keep local text offsets for the exact stats build used for this capture."""
    try:
        table = subprocess.check_output(["nm", "-S", "--defined-only", ROOT / "nt_fastcol_stats.so"],
                                        stderr=subprocess.DEVNULL, text=True)
    except (OSError, subprocess.CalledProcessError):
        return  # Script names and gameplay counters are still usable without nm.
    with (folder / "patch_symbols.tsv").open("w") as out:
        for line in table.splitlines():
            fields = line.split()
            if len(fields) == 4 and fields[2] in ("t", "T"):
                print(fields[0], fields[1], fields[3], sep="\t", file=out)


def patch_ranges(folder):
    table = folder / "patch_symbols.tsv"
    if not table.exists():
        return []
    log = (folder / "game.log").read_text(errors="replace")
    address = next((s.split()[-1] for s in log.splitlines() if s.startswith("[nt_prof] Patch base ")), None)
    if not address:
        return []
    base = int(address, 16)
    with table.open() as f:
        return sorted((base + int(off, 16), base + int(off, 16) + int(size, 16), name)
                      for off, size, name in csv.reader(f, delimiter="\t"))


def spike_scripts(folder, window, worst):
    """Compare main-thread sample counts per frame. A caller can include other scripts."""
    path = folder / "samples.bin"
    symbols = ROOT / "symbols.tsv"
    if not path.exists() or not symbols.exists() or len(worst) == len(window):
        print("  Script comparison unavailable (need samples, symbols and comparison frames).")
        return
    with symbols.open() as f:
        ranges = sorted((int(r["start_va"], 16), int(r["end_va"], 16), r["name"])
                        for r in csv.DictReader(f, delimiter="\t") if r["name"].startswith("gml_"))
    starts = [r[0] for r in ranges]
    native = patch_ranges(folder)
    native_starts = [r[0] for r in native]
    peak, rest = Counter(), Counter()
    patch_peak, patch_rest = Counter(), Counter()
    totals = [0, 0]
    sample = struct.Struct("<I4xQ8QBB6x")
    data = path.read_bytes()
    if len(data) % sample.size:
        print("  Skipping truncated sample data.")
        return
    for frame, ip, *stack in sample.iter_unpack(data):
        if frame not in window or not stack[-1]:
            continue
        j = bisect_right(native_starts, ip) - 1
        if j >= 0 and ip < native[j][1]:
            (patch_peak if frame in worst else patch_rest)[native[j][2]] += 1
        names = set()
        for addr in [ip, *stack[:min(stack[-2], 8)]]:
            i = bisect_right(starts, addr) - 1
            if i >= 0 and addr < ranges[i][1]:
                names.add(ranges[i][2])
        totals[frame in worst] += 1
        (peak if frame in worst else rest).update(names)
    if not all(totals):
        print("  Insufficient main-thread samples to compare scripts.")
        return
    print(f"  Largest increases in main-thread samples/frame, worst {len(worst)} vs remaining "
          f"{len(window)-len(worst)} (estimated callers overlap)")
    print_increases(peak, rest, len(worst), len(window) - len(worst))
    if native:
        print("  Largest increases inside the patch, direct main-thread samples/frame")
        print_increases(patch_peak, patch_rest, len(worst), len(window) - len(worst))


def print_increases(peak, rest, n_peak, n_rest):
    changes = []
    for name, count in peak.items():
        high, other = count / n_peak, rest[name] / n_rest
        if high > other:
            changes.append((high - other, name, high, other))
    for delta, name, high, other in sorted(changes, reverse=True)[:5]:
        print(f"    {name}  {high:.1f} vs {other:.1f}  (+{delta:.1f})")
    if not changes:
        print("    No increase in identified functions.")


def report_spikes(folder, times, window):
    """Include the unfinished site for diagnosis only. Ignore setup and post-route swaps."""
    if not window or any(times[i] is None for i in window):
        print("  No usable desert gameplay timings.")
        return
    ranked = sorted(window, key=times.__getitem__, reverse=True)
    worst = set(ranked[:(len(window) + 19) // 20])
    print(f"  Spike analysis across {len(window)} gameplay frames, median {statistics.median(times[i] for i in window):.2f} ms")
    for frame in ranked[:3]:
        tick = frame - window.start + 1
        print(f"    Frame {frame}, site {(tick-1)//60+1}, tick {tick}, {times[frame]:.2f} ms")
    for filename, keys in (("frames.csv", ("swap_ms", "vertices")),
                           ("grid.csv", ("candidates", "pairs", "contact_moves", "alarm_scanned", "alarm_writes"))):
        if not (folder / filename).exists():
            continue
        with (folder / filename).open() as f:
            rows = {int(r["frame"]): r for r in csv.DictReader(f) if r.get("frame")}
        if not set(window).issubset(rows) or len(window) == len(worst):
            continue
        for key in keys:
            if key in rows[window.start]:
                high = statistics.mean(float(rows[i][key]) for i in worst)
                other = statistics.mean(float(rows[i][key]) for i in window if i not in worst)
                print(f"    {key} per frame, worst 5% vs rest  {high:,.2f} vs {other:,.2f}")
    spike_scripts(folder, window, worst)


def check_game_log(log):
    if "GML ERROR" in log:
        lines = log.split("GML ERROR", 1)[1].splitlines()[1:]
        detail = [s.strip() for s in lines if s.strip(" #=")]
        raise ValueError("GML error\n" + "\n".join(detail[:6]))
    for line in log.splitlines():
        if "VERIFY MISMATCH" in line or "Cannot open X Display" in line:
            raise ValueError(line.strip())


def report_partial(log, verify, folder, spikes=False):
    """Keep useful progress even when a stalled game never flushed frames.csv."""
    frames = []
    start = None
    legs = []
    for line in log.splitlines():
        if line.startswith("[nt_frame] "):
            fields = line.split()
            if int(fields[1]) != len(frames):
                raise ValueError("nonconsecutive swap markers")
            frames.append(float(fields[2]) if len(fields) > 2 else None)
        elif line.startswith("[DESERT] BEGIN "):
            start = len(frames) + 1
            setup = dict(s.split("=", 1) for s in line.split()[2:])
        elif line.startswith("[DESERT] LEG "):
            legs.append((len(frames) + 1, dict(s.split("=", 1) for s in line.split()[2:])))
    if start is not None:
        completed = [(end, state) for end, state in legs if end <= len(frames)]
        print(f"  Partial desert capture, {len(completed)}/6 sites completed")
        if all(key in setup for key in ("layout", "enemies", "gold")):
            print("  Layout {layout}, {enemies} enemies, {gold} Golden Scorpions".format(**setup))
        aligned = all(stop == start + 60 * i for i, (stop, _) in enumerate(completed, 1))
        if completed:
            end, state = completed[-1]
            print(f"  At tick {state['tick']}, {state['shots']} shots, {state['kills']} kills")
            if verify and (folder / "grid.csv").exists() and end > start:
                report_grid(folder, range(start, end))
            ms = frames[start:end]
            if not verify and aligned and None not in ms:
                for i, (stop, leg) in enumerate(completed, 1):
                    mean = statistics.mean(frames[stop-60:stop])
                    print(f"  Site {i} mean {mean:.2f} ms, cumulative kills {leg['kills']}")
                print(f"  Mean for completed sites only = {statistics.mean(ms):.2f} ms")
        if not verify and len(completed) < 6:
            tail = frames[completed[-1][0] if completed else start:]
            if 0 < len(tail) < 60 and None not in tail:
                print(f"  Site {len(completed)+1} incomplete, first {len(tail)}/60 frames "
                      f"averaged {statistics.mean(tail):.2f} ms (excluded from site mean)")
        if spikes:
            stop = min(start + 360, len(frames))
            if aligned and stop - start <= 60 * (len(completed) + 1):
                report_spikes(folder, frames, range(start, stop))
            else:
                print("  Skipped spike analysis due to misaligned site markers.")
    elif spikes:
        print("  No desert gameplay captured before the timeout.")


def read_run(folder, marker, frames, patched, verify, stats=False, status=0, combat=None, spikes=False):
    log = (folder / "game.log").read_text(errors="replace")
    check_game_log(log)
    header = next((s for s in log.splitlines() if "[nt_fastcol] Portable Active" in s), "")
    required = (f"Verify={int(verify)}", "FastGrid=1", "Spatial=1/1/1/1", "FastMask=1")
    if spikes and "[DESERT] BEGIN " in log and not all(token in header for token in required):
        raise ValueError("spike analysis requires a patched run with verification off")
    if combat is not None:
        if not all(token in header for token in (f"EB2={int(combat)}", f"EnemyContact={int(combat)}")):
            raise ValueError("unexpected combat optimization settings")
    if "[benchmark] Time limit reached" in log and status in (0, 124, 137):
        print("  Time limit reached. Using partial capture." if spikes else
              "  Timed out. Excluded from the full comparison.")
        report_partial(log, verify, folder, spikes)
        return None
    if "Window closed" in log and marker not in log:
        report_partial(log, verify, folder)
        raise ValueError("game window closed early, stopping comparison")
    if status:
        raise ValueError(f"game exited with status {status}")
    if marker not in log:
        raise ValueError(f"scenario incomplete, missing {marker}")
    if patched:
        if not all(token in header for token in required):
            raise ValueError("expected optimizations or verification unavailable")
    elif "[nt_fastcol]" in log:
        raise ValueError("unexpected patch in vanilla run")
    with (folder / "frames.csv").open() as f:
        times = [float(r["frame_ms"]) for r in csv.DictReader(f)]
    if len(times) != frames:
        raise ValueError(f"expected {frames} frames, recorded {len(times)}")
    window, setup = range(frames), ()
    if marker == "DESERT_DONE":
        window, setup = desert_window(log, frames, None if verify else times)
    if not spikes and (stats or (folder / "grid.csv").exists()):
        report_grid(folder, window)
    slow = {i for i in window if times[i] >= 35}
    if spikes:
        report_spikes(folder, times, window)
    elif not verify:
        report_samples(folder, slow)
    ms = sorted(times[i] for i in window)
    return Result(statistics.mean(ms), ms[(95*len(ms)-1)//100], len(slow), window, setup)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("scenario", choices=SCENARIOS, nargs="?", default="explosions")
    parser.add_argument("--report", type=Path, help="read a previous comparison without launching the game")
    parser.add_argument("--spikes", action="store_true",
                        help="profile one optimized l30_desert run or replay a single run directory")
    parser.add_argument("--combat", action="store_true",
                        help="compare the previous patch with both new collision shortcuts enabled")
    parser.add_argument("--timeout", type=int, default=25, metavar="SECONDS",
                        help="wall-clock limit per game launch (default %(default)s seconds)")
    args = parser.parse_args()
    if args.timeout <= 0:
        parser.error("--timeout must be a positive number of seconds")
    if args.spikes and (args.scenario != "l30_desert" or args.combat):
        parser.error("--spikes requires l30_desert and cannot be combined with --combat")
    scenario = args.scenario
    marker, frames = SCENARIOS[scenario]
    output = args.report or Path(tempfile.mkdtemp(prefix=f"out_{scenario}_", dir=ROOT))
    print(f"Results directory {output}", flush=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("NT_FASTCOL_", "NT_PROF_"))}
    env.update(NT_BENCH_MOD=f"bench_{scenario}.mod.gml", NT_PROF_MAX_FRAMES=str(frames),
               NT_PROF_FRAME_MARKERS=str(int(scenario == "l30_desert")),
               NT_PROF_MAX_SEC=str(args.timeout), NT_PROF_AUTOSTART="1")
    combat = args.combat or (args.report and not args.spikes and (output / "1_previous").is_dir())
    baseline = "previous" if combat else "vanilla"
    order = ["patched"] if args.spikes else ["verify", baseline, "patched", "patched", baseline]
    if not args.report:
        if args.spikes:
            print(f"Profiling one optimized run for up to {args.timeout}s.")
        else:
            print(f"Up to {args.timeout}s each. Verify correctness, then time {' / '.join(order[1:])}.")
    runs = {baseline: [], "patched": []}
    timeouts = 0
    for i, label in enumerate(order):
        folder = output if args.spikes else output / f"{i}_{label}"
        verify, patched = label == "verify", label != "vanilla"
        stats = (verify or args.spikes) and not args.report and (ROOT / "nt_fastcol_stats.so").exists()
        print(f"{label} ({i+1}/{len(order)})", flush=True)
        try:
            status = 0
            if not args.report:
                if args.spikes and stats:
                    save_patch_symbols(folder)
                if combat:
                    disabled = str(int(label == baseline))
                    env.update(NT_FASTCOL_NO_ENEMY_OPT=disabled, NT_FASTCOL_NO_EB2_OPT=disabled)
                env.update(NT_PROF_OUT=str(folder), NT_FASTCOL_VERIFY=str(int(verify)),
                           NT_USE_FASTCOL=str(int(patched)), NT_PROF_GRID=str(int(stats)))
                status = subprocess.run([ROOT / "run_bench.sh"], env=env, stdout=subprocess.DEVNULL).returncode
            row = read_run(folder, marker, frames, patched, verify, stats, status,
                           label != baseline if combat else None, spikes=args.spikes)
        except (ValueError, KeyError, OSError, struct.error) as exc:
            raise SystemExit(f"{exc}\nSee {folder / 'game.log'}") from exc
        if args.spikes:
            return
        if row is None:
            timeouts += 1
        elif not verify:
            runs[label].append(row)
            print(f"  mean {row.mean:.2f} ms, p95 {row.p95:.2f} ms, {row.slow}/{len(row.window)} slow frames")
    if timeouts:
        print(f"{timeouts}/5 runs timed out. No verified full-run ratio available.")
        return
    timed = runs[baseline] + runs["patched"]
    if len({r.setup for r in timed}) != 1 or len({len(r.window) for r in timed}) != 1:
        print("Different populations, layouts, shot counts or sample lengths. Compare the individual runs above.")
        return
    means = {label: statistics.mean(r.mean for r in rows) for label, rows in runs.items()}
    for label, value in means.items():
        print(f"{label} mean across {len(runs[label])} runs = {value:.2f} ms")
    if means["patched"] > 0:
        print(f"Frame-time ratio ({baseline} / patched) = {means[baseline]/means['patched']:.2f}x")


if __name__ == "__main__":
    main()
