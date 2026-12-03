#!/usr/bin/env bash
# Run the recompiled JSRF from the project root, logging to run.out/run.err.
#
#   bash run.sh                          # run until closed
#   SECS=45 bash run.sh                  # stop after 45 s
#   RECOMP_GPU_SCALE=3 bash run.sh       # any switch, for this run only
#
# Settings come from, strongest first: the environment, jsrf.ini (player
# settings; written with defaults on the first run), and the game's own
# defaults in src/main.c (k_jsrf_defaults: what JSRF needs to run at all).
# Every RECOMP_* switch is documented in
# ../xboxrecomp/docs/runtime/environment-variables.md
#
# RECOMP_WATCHDOG_SECS=N dumps registers and the guest stack after N seconds
# and then EXITS (code 3) -- unconditionally: it is a timer, not a hang
# detector. Pass it only once the game has stopped, to see where it is.
set -uo pipefail
cd "$(dirname "$0")"

if [[ -n "${SECS:-}" ]]; then
    timeout "$SECS" ./build/Release/jsrf_recomp.exe > run.out 2> run.err
else
    ./build/Release/jsrf_recomp.exe > run.out 2> run.err
fi
echo "exit=$? (124 = SECS timeout, 3 = watchdog; log in run.err)"
