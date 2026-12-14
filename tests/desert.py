"""Check the scoring window and the benchmark rejection paths with a synthetic trace."""
import contextlib
import io
from pathlib import Path
import struct
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from compare_bench import read_run, desert_window

events = ["[DESERT] GENERATE blood=1"]
for frame in range(540):
    if frame in range(100, 461, 60):
        tick = frame - 100
        state = (f"tick={tick} area=1-2 loop=30 hard=482 seed=30102 layout=123 sites=6 "
                 "floor=250 walls=490 enemies=300 native=3 added=9 gold=12 peak=46 "
                 f"blood=1 laser=1 scarier=1 shots={tick//30} kills={tick//60}")
        events.append(f"[DESERT] {'BEGIN' if tick == 0 else 'LEG'} {state}")
        if tick == 360:
            events.append(f"[DESERT] DESERT_DONE {state}")
    events.append(f"[nt_frame] {frame}")
log = "\n".join(events)
with tempfile.TemporaryDirectory() as tmp, contextlib.redirect_stdout(io.StringIO()):
    dest = Path(tmp)
    (dest / "game.log").write_text(log)
    (dest / "frames.csv").write_text("frame_ms\n" + "500\n"*101 + "33\n"*359 + "51\n" + "200\n"*79)
    row = read_run(dest, "DESERT_DONE", 540, False, False)
    assert row.window == range(101, 461) and row.slow == 1
    assert row.mean == 33.05 and row.p95 == 33
    partial = [line + " 18.500" if line.startswith("[nt_frame] ") else line
               for line in log.split("[nt_frame] 180")[0].splitlines()]
    partial.append("[benchmark] Time limit reached (25s)")
    (dest / "game.log").write_text("\n".join(partial))
    with contextlib.redirect_stdout(io.StringIO()) as summary:
        assert read_run(dest, "DESERT_DONE", 540, False, False, status=124) is None
    assert "1/6 sites completed" in summary.getvalue() and "18.50 ms" in summary.getvalue()
    assert "Layout 123, 300 enemies, 12 Golden Scorpions" in summary.getvalue()
    assert "Site 1 mean 18.50 ms, cumulative kills 1" in summary.getvalue()
    assert "Site 2 incomplete, first 19/60 frames" in summary.getvalue()
    # Keep spikes in the unfinished site, ignore setup and other threads,
    # and count a repeated caller only once per sample.
    spikes = "\n".join(partial).replace("179 18.500", "179 155.000").replace("100 18.500", "100 900.000")
    (dest / "game.log").write_text("[nt_fastcol] Portable Active Verify=0 FastGrid=1 "
                                   "Spatial=1/1/1/1 FastMask=1\n" + spikes)
    (dest / "patch_symbols.tsv").write_text("10\t20\thook_rtree_search\n")
    with (dest / "game.log").open("a") as out:
        out.write("\n[nt_prof] Patch base 0x7f000000\n")
    sample = struct.Struct("<I4xQ8QBB6x")
    alarm, bloom = 0xfde160, 0x12bb550
    (dest / "samples.bin").write_bytes(
        sample.pack(179, 0x7f000011, *([0]*8), 0, 1) * 4 +
        sample.pack(179, 0x7f000030, *([0]*8), 0, 1) * 8 +
        sample.pack(179, alarm + 1, alarm, *([0]*7), 1, 1) * 8 +
        sample.pack(179, bloom, *([0]*8), 0, 0) * 20 +
        sample.pack(100, bloom, *([0]*8), 0, 1) * 20 +
        sample.pack(110, bloom, *([0]*8), 0, 1))
    with contextlib.redirect_stdout(io.StringIO()) as summary:
        read_run(dest, "DESERT_DONE", 540, True, False, spikes=True)
    assert "Frame 179, site 2, tick 79, 155.00 ms" in summary.getvalue()
    assert "gml_Script_ft_proc_alarms_for  2.0 vs 0.0" in summary.getvalue()
    assert "scrDrawBloom" not in summary.getvalue()
    assert "hook_rtree_search  1.0 vs 0.0" in summary.getvalue()
    (dest / "patch_symbols.tsv").unlink()
    (dest / "samples.bin").unlink()
    (dest / "game.log").write_text("VERIFY MISMATCH point\n" + "\n".join(partial))
    try:
        read_run(dest, "DESERT_DONE", 540, True, True, status=124)
    except ValueError as exc:
        assert "VERIFY MISMATCH" in str(exc)
    else:
        raise AssertionError("Timeout hid verification failure")
    header = ("frame,inserts,reinserts,unchanged,same_cells,large_inserts,patch_bbox_calls,"
              "queries,candidates,duplicates,large_candidates,pairs\n")
    data = "".join(f"{i},4,3,1,1,0,1,1,3,1,0,1\n" for i in range(540))
    (dest / "grid.csv").write_text(header + data)
    (dest / "game.log").write_text("[nt_fastcol] Portable Active Verify=1 FastGrid=1 "
                                   "Spatial=1/1/1/1 FastMask=1\n" + log)
    with contextlib.redirect_stdout(io.StringIO()) as summary:
        read_run(dest, "DESERT_DONE", 540, True, True, True)
    assert "Bounds updates 1,080" in summary.getvalue() and "emitted pairs 360" in summary.getvalue()
    (dest / "game.log").write_text("\n".join(partial))
    extended = header.rstrip() + ",eb2_calls,eb2_skips,contact_calls,contact_skips\n"
    (dest / "grid.csv").write_text(extended + data.replace("\n", ",4,3,7,2\n"))
    with contextlib.redirect_stdout(io.StringIO()) as summary:
        assert read_run(dest, "DESERT_DONE", 540, True, True, True, 124) is None
    assert "180/240 EnemyBullet2" in summary.getvalue() and "120/420 directional" in summary.getvalue()
    latest = extended.rstrip() + ",contact_moves\n"
    (dest / "grid.csv").write_text(latest + data.replace("\n", ",4,3,7,2,4\n"))
    with contextlib.redirect_stdout(io.StringIO()) as summary:
        assert read_run(dest, "DESERT_DONE", 540, True, True, True, 124) is None
    assert "Optimized movement 240, original enemy handler 60" in summary.getvalue()
    dense = latest.rstrip() + ",step_checked,step_reused,dense_rebuilt,dense_tested,dense_passed\n"
    (dest / "grid.csv").write_text(dense + data.replace("\n", ",4,3,7,2,4,8,0,16,64,5\n"))
    with contextlib.redirect_stdout(io.StringIO()) as summary:
        assert read_run(dest, "DESERT_DONE", 540, True, True, True, 124) is None
    assert "Step list checks 480, reused decisions 0" in summary.getvalue()
    assert "dense bounds rebuilt 960, passed 300/3,840" in summary.getvalue()
    alarms = dense.rstrip() + ",alarm_checked,alarm_scanned,alarm_writes\n"
    (dest / "grid.csv").write_text(alarms + data.replace("\n", ",4,3,7,2,4,8,0,16,64,5,12,0,0\n"))
    with contextlib.redirect_stdout(io.StringIO()) as summary:
        assert read_run(dest, "DESERT_DONE", 540, True, True, True, 124) is None
    assert "Alarm predictions checked 720" in summary.getvalue()
    (dest / "game.log").write_text("[nt_fastcol] Portable Active Verify=1 FastGrid=1 "
                                   "Spatial=1/1/1/1 FastMask=1\n" + log)
    (dest / "grid.csv").write_text(header + data.replace("\n101,", "\n102,"))
    try:
        read_run(dest, "DESERT_DONE", 540, True, True, True)
    except ValueError as exc:
        assert "grid counters" in str(exc)
    else:
        raise AssertionError("Accepted duplicate grid frame")
    desert_window(log.replace("shots=12", "shots=10"), 540)
    # Move the first completed leg one swap later without dropping frame IDs.
    lines = log.splitlines()
    leg = lines.index("[nt_frame] 160") - 1
    lines[leg], lines[leg + 1] = lines[leg + 1], lines[leg]
    try:
        desert_window("\n".join(lines), 540)
    except ValueError as exc:
        assert "60 frames" in str(exc)
    else:
        raise AssertionError("Accepted a paused leg")
    for old, new in [("loop=30", "loop=3"), ("area=1-2", "area=1-1"), ("gold=12", "gold=0"),
                     ("GENERATE blood=1", "GENERATE blood=0"), ("blood=1 laser", "blood=0 laser"),
                     ("[DESERT] GENERATE blood=1\n", ""),
                     ("laser=1", "laser=0"), ("scarier=1", "scarier=0"), ("shots=12", "shots=9"),
                     ("shots=6", "shots=7"), ("kills=6", "kills=0"),
                     ("[nt_frame] 234\n", ""), ("tick=240", "tick=241"), ("peak=46", "peak=0")]:
        try:
            desert_window(log.replace(old, new), 540)
        except ValueError:
            pass
        else:
            raise AssertionError(f"Bad desert trace accepted after replacing {old}")
print("PASS: desert area, loop, population, crown, mutations, shots, kills and timing window")
