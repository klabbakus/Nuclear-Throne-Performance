#!/bin/bash
# Launch the native Linux game with the performance patch.
set -euo pipefail

root=$(cd -- "$(dirname -- "$0")" && pwd -P)
patch="$root/nt_fastcol.so"
if [[ ${1:-} == --copy ]]; then
    shift
    game="$root/../nuclear-throne"
else
    game=${NT_GAME_DIR:-"$HOME/.local/share/Steam/steamapps/common/Nuclear Throne"}
fi

if [[ ! -x "$game/nuclearthrone" ]]; then
    echo "Cannot find the native Linux game at $game/nuclearthrone" >&2
    echo "Set NT_GAME_DIR to the game folder, or use the DLL for Proton." >&2
    exit 1
fi
if [[ ! -f $patch ]]; then
    echo "Run 'make nt_fastcol.so' in $root first." >&2
    exit 1
fi
if [[ $patch == *[[:space:]:]* ]]; then
    echo "LD_PRELOAD requires a patch folder without spaces or colons." >&2
    exit 1
fi

cd -- "$game"
if [[ -d lib ]]; then
    export LD_LIBRARY_PATH="$PWD/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
fi
export SteamAppId="${SteamAppId:-242680}"
export LD_PRELOAD="$patch${LD_PRELOAD:+:$LD_PRELOAD}"
exec ./nuclearthrone "$@"
