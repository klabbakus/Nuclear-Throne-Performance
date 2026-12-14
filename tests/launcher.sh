#!/bin/bash
set -euo pipefail
tmp=$(mktemp -d)
unset NT_PROF_MAX_SEC
trap 'rm -rf -- "$tmp"' EXIT
game="$tmp/nuclear-throne"
root="$tmp/nt-perf"
home="$root/fakehome/.config/nuclearthrone"
mkdir -p "$game/mods" "$game/assets" "$home/mods" "$tmp/stages"
cp run_bench.sh "$root/"
printf 'benchmark\n' > "$root/bench_l30.mod.gml"
for dir in "$game/mods" "$home/mods"; do
    printf 'original startup\n' > "$dir/startup.txt"
    printf 'original mod\n' > "$dir/bench_l30.mod.gml"
done
printf 'int stub;\n' | cc -shared -fPIC -x c - -o "$root/nt_prof.so"
cat > "$game/nuclearthrone" <<'STUB'
#!/bin/bash
set -eu
[[ $NT_PROF_MAX_SEC == 25 ]]
for dir in mods "$HOME/.config/nuclearthrone/mods"; do
    grep -qx '/loadmod bench_l30.mod.gml' "$dir/startup.txt"
    grep -qx 'benchmark' "$dir/bench_l30.mod.gml"
done
python3 - "$HOME/.config/nuclearthrone/settings.json" "$2" <<'PY'
import json, sys
with open(sys.argv[1]) as f:
    config = json.load(f)
assert config == {"audio": {"master_volume": float(sys.argv[2]), "music_volume": 0.4},
                  "game": {"framerate": 60, "autopause": False},
                  "video": {"screenshake": 0, "freeze_frames": 0, "vsync": False}}
PY
exit "$1"
STUB
chmod +x "$game/nuclearthrone"
for code in 0 42; do
    volume=0.7
    expected=0.05
    if [[ $code == 42 ]]; then volume=0; expected=0; fi
    original='{"audio":{"master_volume":'"$volume"',"music_volume":0.4},"game":{"framerate":60,"autopause":true},"video":{"screenshake":1,"freeze_frames":0.8,"vsync":false}}'
    printf '%s\n' "$original" > "$home/settings.json"
    result=0
    TMPDIR="$tmp/stages" "$root/run_bench.sh" "$code" "$expected" || result=$?
    [[ $result == "$code" ]]
    [[ $(cat "$home/settings.json") == "$original" ]]
    [[ -z $(ls -A "$tmp/stages") ]]
    for dir in "$game/mods" "$home/mods"; do
        grep -qx 'original startup' "$dir/startup.txt"
        grep -qx 'original mod' "$dir/bench_l30.mod.gml"
    done
done
echo 'PASS: volume cap, mute, no shake, no freeze frames, no autopause and settings isolation'

# Drive the comparison tool through all five launches without a graphical session.
cp compare_bench.py "$root/"
cp "$root/nt_prof.so" "$root/nt_fastcol.so"
cp bench_l30_desert.mod.gml "$root/"
printf 'benchmark\n' > "$root/bench_explosions.mod.gml"
cat > "$game/nuclearthrone" <<'STUB'
#!/bin/bash
set -eu
[[ "$NT_PROF_DONE_PATH" == "$HOME/.config/nuclearthrone/bench_done" ]]
if [[ $NT_BENCH_MOD == bench_l30_desert.mod.gml ]]; then
    for dir in mods "$HOME/.config/nuclearthrone/mods"; do
        diff -u - "$dir/startup.txt" <<'STARTUP'
/stdout
/gml UberCont.opt.modloader = { show_mod_list: false }
/loadmod bench_l30_desert.mod.gml
STARTUP
    done
    if [[ ${SPIKES:-0} == 1 ]]; then
        [[ $NT_USE_FASTCOL == 1 && $NT_FASTCOL_VERIFY == 0 && $NT_PROF_MAX_SEC == 25 ]]
        [[ $NT_PROF_FRAME_MARKERS == 1 && $NT_PROF_GRID == 1 ]]
        echo '[nt_fastcol] Portable Active Verify=0 FastGrid=1 Spatial=1/1/1/1 FastMask=1'
        echo '[DESERT] BEGIN tick=0'
        echo '[nt_frame] 0 999'
        echo '[nt_frame] 1 36'
        echo '[nt_frame] 2 105'
        echo '[benchmark] Time limit reached (saving partial profile)'
        exit 0
    fi
    # Replay the engine's failure format to check the CLI diagnostic.
    echo '[nt_prof] === GML ERROR (abort=0) ==='
    echo '#########################'
    echo 'Unable to get variable modloader from object 0x1234'
    echo 'gml_Script_chat_draw (line 108)'
    exit 2
fi
if grep -q 'opt.modloader' mods/startup.txt; then exit 3; fi
if [[ $NT_USE_FASTCOL == 1 ]]; then
    active=$((1-${NT_FASTCOL_NO_EB2_OPT:-0}))
    [[ $active == $((1-${NT_FASTCOL_NO_ENEMY_OPT:-0})) ]]
    echo "[nt_fastcol] Portable Active (EB2=$active, EnemyContact=$active, FastGrid=1, Spatial=1/1/1/1, FastMask=1, Verify=$NT_FASTCOL_VERIFY)"
fi
if [[ ${STALL:-0} == 1 ]]; then
    [[ $NT_PROF_MAX_SEC == 1 ]]
    case "${NT_PROF_OUT##*/}" in
        0_verify) exec sleep 20 ;;
        1_vanilla) trap '' TERM; exec sleep 20 ;;
        2_patched) echo '[benchmark] Time limit reached (saving partial profile)'; exit 0 ;;
    esac
else
    [[ $NT_PROF_MAX_SEC == 25 ]]
fi
echo '[EXPLO] EXPLO_DONE'
echo frame_ms > "$NT_PROF_OUT/frames.csv"
for ((i=0;i<NT_PROF_MAX_FRAMES-${SHORTEN:-0};i++)); do
    echo 34.00
done >> "$NT_PROF_OUT/frames.csv"
STUB
if NT_STARTUP_EXTRA='' python3 "$root/compare_bench.py" l30_desert > "$tmp/desert" 2>&1; then
    echo "Unexpected acceptance of a failed desert benchmark" >&2
    exit 1
fi
grep -q 'Unable to get variable modloader' "$tmp/desert"
grep -q 'gml_Script_chat_draw (line 108)' "$tmp/desert"
grep -q '0_verify/game.log' "$tmp/desert"
echo 'PASS: desert startup order and GML error reporting'
cp "$root/nt_fastcol.so" "$root/nt_fastcol_stats.so"
SPIKES=1 python3 "$root/compare_bench.py" l30_desert --spikes > "$tmp/spikes"
rm "$root/nt_fastcol_stats.so"
grep -q 'patched (1/1)' "$tmp/spikes"
grep -q 'Frame 2, site 1, tick 2, 105.00 ms' "$tmp/spikes"
capture=$(sed -n 's/^Results directory //p' "$tmp/spikes")
python3 "$root/compare_bench.py" l30_desert --spikes --report "$capture" > "$tmp/spike_replay"
grep -q 'across 2 gameplay frames' "$tmp/spike_replay"
echo 'PASS: single optimized spike capture and log-only replay'
python3 "$root/compare_bench.py" > "$tmp/summary"
grep -q 'patched mean across 2 runs = 34.00' "$tmp/summary"
python3 "$root/compare_bench.py" --combat > "$tmp/combat"
grep -q 'Frame-time ratio (previous / patched) = 1.00x' "$tmp/combat"
capture=$(sed -n 's/^Results directory //p' "$tmp/combat")
python3 "$root/compare_bench.py" --report "$capture" > "$tmp/combat_replay"
grep -q 'previous mean across 2 runs = 34.00' "$tmp/combat_replay"
if SHORTEN=1 python3 "$root/compare_bench.py" > "$tmp/short" 2>&1; then
    echo "Unexpected acceptance of a truncated benchmark" >&2
    exit 1
fi
grep -q 'expected 260 frames, recorded 259' "$tmp/short"
echo 'PASS: paired benchmark orchestration and rejection of truncated runs'
if python3 "$root/compare_bench.py" --timeout 0 > "$tmp/invalid" 2>&1; then
    echo "Unexpected acceptance of a disabled watchdog" >&2
    exit 1
fi
STALL=1 TMPDIR="$tmp/stages" timeout 10s python3 "$root/compare_bench.py" --timeout 1 > "$tmp/limited" 2>&1 ||
    { cat "$tmp/limited"; exit 1; }
grep -q 'vanilla (5/5)' "$tmp/limited"
grep -q '3/5 runs timed out' "$tmp/limited"
if grep -q 'Frame-time ratio' "$tmp/limited"; then exit 1; fi
[[ -z $(ls -A "$tmp/stages") ]]
capture=$(sed -n 's/^Results directory //p' "$tmp/limited")
python3 "$root/compare_bench.py" --report "$capture" > "$tmp/replay"
grep -q '3/5 runs timed out' "$tmp/replay"
echo 'PASS: per-run watchdog, forced stop, partial capture, cleanup and replay'
