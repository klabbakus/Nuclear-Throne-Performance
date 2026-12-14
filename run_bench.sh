#!/bin/bash
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "$0")" && pwd -P)
GAME="$ROOT/../nuclear-throne"
OUT_DIR=${NT_PROF_OUT:-"$ROOT/out"}
mkdir -p -- "$OUT_DIR"
OUT_DIR=$(cd -- "$OUT_DIR" && pwd -P)
BENCH_MOD=${NT_BENCH_MOD:-bench_l30.mod.gml}
if [[ ! $BENCH_MOD =~ ^[a-zA-Z0-9_-]+\.mod\.gml$ || ! -f $ROOT/$BENCH_MOD ]]; then
    echo "Expected a benchmark mod filename in $ROOT" >&2
    exit 2
fi

# GameMaker reads mods beside its executable as well as under HOME. Stage both
# locations privately so even a failed or concurrent run leaves both originals intact.
stage=$(mktemp -d -- "${TMPDIR:-/tmp}/nt-bench.XXXXXXXX")
stage=$(cd -- "$stage" && pwd -P)
trap 'rm -rf -- "$stage"' EXIT
mkdir -p "$stage/game/mods" "$stage/home"
cp --reflink=auto "$GAME/nuclearthrone" "$stage/game/"
ln -s "$GAME/assets" "$stage/game/assets"
if [[ -d $GAME/mods ]]; then
    cp -aL "$GAME/mods/." "$stage/game/mods/"
fi
if [[ -d $ROOT/fakehome/.config/nuclearthrone ]]; then
    mkdir -p "$stage/home/.config"
    cp -aL "$ROOT/fakehome/.config/nuclearthrone" "$stage/home/.config/"
fi
config="$stage/home/.config/nuclearthrone"
mkdir -p "$config/mods"
# Apply benchmark options before startup, only to the private copy.
python3 - "$config/settings.json" <<'PY'
import json
from pathlib import Path
import sys

path = Path(sys.argv[1])
settings = json.loads(path.read_text()) if path.exists() else {}
audio = settings.setdefault("audio", {})
audio["master_volume"] = min(0.05, float(audio.get("master_volume", 1)))
settings.setdefault("game", {})["autopause"] = False
settings.setdefault("video", {}).update(screenshake=0.0, freeze_frames=0.0)
path.write_text(json.dumps(settings))
PY
rm -f -- "$config/bench_done"
{
    printf '/stdout\n'
    # chat_draw reads this option during a forced room transition, before
    # the usual menu has initialized it. Set it before loading the mod.
    case "$BENCH_MOD" in
        bench_l30_desert.mod.gml|bench_*dugout*.mod.gml|bench_throne2*.mod.gml)
            printf '/gml UberCont.opt.modloader = { show_mod_list: false }\n'
            ;;
    esac
    if [[ -n ${NT_STARTUP_EXTRA:-} ]]; then
        printf '%b\n' "$NT_STARTUP_EXTRA"
    fi
    printf '/loadmod %s\n' "$BENCH_MOD"
} > "$stage/startup.txt"
for dir in "$config/mods" "$stage/game/mods"; do
    cp --remove-destination "$ROOT/$BENCH_MOD" "$stage/startup.txt" "$dir/"
done

preload="$ROOT/nt_prof.so"
if [[ ${NT_USE_FASTCOL:-0} == 1 ]]; then
    if [[ ${NT_PROF_GRID:-0} == 1 ]]; then
        preload+=":$ROOT/nt_fastcol_stats.so"
    else
        preload+=":$ROOT/nt_fastcol.so"
    fi
fi
cd "$stage/game"
export NT_PROF_DONE_PATH="$config/bench_done"
export NT_PROF_OUT="$OUT_DIR" NT_PROF_SYMS="$ROOT/symbols.tsv"
export NT_PROF_MAX_FRAMES="${NT_PROF_MAX_FRAMES:-420}"
export NT_PROF_MAX_SEC="${NT_PROF_MAX_SEC:-25}"
if [[ ! $NT_PROF_MAX_SEC =~ ^[1-9][0-9]*$ ]]; then
    echo "NT_PROF_MAX_SEC must be a positive whole number of seconds" >&2
    exit 2
fi
export NT_PROF_SLOW_MS="${NT_PROF_SLOW_MS:-35}"
export NT_PROF_AUTOSTART="${NT_PROF_AUTOSTART:-1}"
auth=${XAUTHORITY:-$HOME/.Xauthority}
# The profiler saves on a buffer swap. Guard the game process group separately
# so startup or a single stalled frame cannot block the rest of the comparison.
status=0
timeout --verbose --kill-after=1s "${NT_PROF_MAX_SEC}s" env \
HOME="$stage/home" XDG_CONFIG_HOME="$stage/home/.config" XDG_DATA_HOME="$stage/home/.local/share" \
XAUTHORITY="$auth" DISPLAY="${DISPLAY:-:0}" SteamAppId=242680 \
LD_LIBRARY_PATH="$GAME/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" LD_PRELOAD="$preload" \
    stdbuf -i0 -o0 -e0 ./nuclearthrone "$@" 2>&1 | tee "$OUT_DIR/game.log" || status=$?
if [[ $status == 124 || $status == 137 ]] && grep -q '^timeout:' "$OUT_DIR/game.log"; then
    printf '\n[benchmark] Time limit reached (%ss)\n' "$NT_PROF_MAX_SEC" | tee -a "$OUT_DIR/game.log"
fi
exit "$status"
