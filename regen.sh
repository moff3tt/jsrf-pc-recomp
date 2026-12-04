#!/usr/bin/env bash
# Regenerate JSRF's recompiled C from default.xbe and rebuild the exe.
#
#   bash regen.sh            # full pipeline + build
#   bash regen.sh --no-build # pipeline only
#
# Seeds discovered at runtime go in config/seed_functions.json; add them with
#   (cd ../xboxrecomp && py -3 -m tools.seed_from_log ../jsrf/<run>.err \
#       game_files/default.xbe --functions tools/disasm/output/functions.json \
#       --seeds ../jsrf/config/seed_functions.json \
#       --analysis-json game_files/jsrf_analysis.json)
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
TK="${XBOXRECOMP_DIR:-$HERE/../xboxrecomp}"
XBE="$HERE/game/default.xbe"

# cmake from PATH, else the copy Visual Studio installs.
CMAKE=$(command -v cmake || true)
if [[ -z "$CMAKE" ]]; then
    for vs in "/c/Program Files/Microsoft Visual Studio"/*/*               "/c/Program Files (x86)/Microsoft Visual Studio"/*/*; do
        c="$vs/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
        [[ -x "$c" ]] && CMAKE="$c"
    done
fi
[[ -n "$CMAKE" ]] || { echo "cmake not found: install Visual Studio's C++ tools" >&2; exit 1; }

[[ -f "$XBE" ]] || { echo "$XBE missing: run setup.sh with your disc image first" >&2; exit 1; }

cd "$TK"
# The section map the disassembler reads back (<xbe stem>_analysis.json).
ls "$HERE"/game/*_analysis.json >/dev/null 2>&1     || py -3 -m tools.xbe_parser "$XBE" --json "$HERE/game/default_analysis.json"
# No --text-only: JSRF has code in its D3D, DSOUND, MMATRIX, XGRPH and XPP
# sections, and --text-only would leave all of it out.
py -3 -m tools.disasm "$XBE" --seed-functions "$HERE/config/seed_functions.json"
py -3 -m tools.func_id "$XBE"
py -3 -m tools.abi_analysis "$XBE"
py -3 -m tools.recomp "$XBE" --all --split 250 \
    --game-name "Jet Set Radio Future" --gen-dir "$HERE/src/recomp/gen" \
    --exclude-manual "$HERE/src/jsrf_overrides.c"

if [[ "${1:-}" != "--no-build" ]]; then
    cd "$HERE"
    [[ -d build ]] || "$CMAKE" -S . -B build -A x64
    "$CMAKE" --build build --config Release --parallel
fi
