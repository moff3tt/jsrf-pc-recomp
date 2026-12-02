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
TK="$HERE/../xboxrecomp"
XBE=game_files/default.xbe
CMAKE_BIN="/c/Program Files (x86)/Microsoft Visual Studio/18/BuildTools/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin"

cd "$TK"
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
    [[ -d build ]] || "$CMAKE_BIN/cmake.exe" -S . -B build -G "Visual Studio 18 2026" -A x64
    "$CMAKE_BIN/cmake.exe" --build build --config Release --parallel
fi
