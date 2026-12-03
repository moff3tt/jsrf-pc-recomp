#!/usr/bin/env bash
# Launch the recompiled JSRF with the bring-up settings.
#
#   bash run.sh               # run until closed; log in run.err
#   SECS=45 bash run.sh       # stop after 45 s
#
# Every RECOMP_* switch is documented in
# ../xboxrecomp/docs/runtime/environment-variables.md
set -uo pipefail
cd "$(dirname "$0")"

# JSRF statically links the XDK's Direct3D: it writes NV2A pushbuffers
# itself, so frames only exist if the executor runs them.
export RECOMP_PB_EXEC=1
export RECOMP_PB_WALK=dma        # walk like the DMA engine; delivers GET per command
export RECOMP_VBLANK=paced       # 60 Hz vblank interrupts
# Hold each flip for its vblank, as the console's FLIP_STALL does. Without
# it nothing limits the title to 60 Hz once the D3D11 back end presents
# without waiting on the compositor: the attract demo ran at up to 136 fps.
export RECOMP_FLIP_PACING="${RECOMP_FLIP_PACING-1}"
export RECOMP_FB_WINDOW=1        # window showing the guest framebuffer
export RECOMP_AC97_READY=1       # emulated APU (audio)
# No periodic SSL interrupt. JSRF's DirectSound programs SSL as a DSP
# watchdog: when it fires, its DPC (0x001A2497) resets both DSPs and stalls
# 10 ms (sub_001A1BC6). The stubbed DSP never holds it off, so with the tick
# that ran every 43 ms: holes in the music and a timer thread (vblank, every
# DPC) blocked a fifth of the time.
export RECOMP_APU_SSL_TICK="${RECOMP_APU_SSL_TICK-0}"
# Reuse freed guest heap. Without it JSRF runs the 48 MB heap out after
# "Now Loading" (Beat.dat alloc fails -> JSRF_FATAL.ERR -> black screen).
export RECOMP_HEAP_RECLAIM="${RECOMP_HEAP_RECLAIM-1}"
# Honour SignalState writes to KEVENTs the title touches directly. D3D's
# BlockUntilVerticalBlank (sub_0018CE50) clears the vblank event by writing
# SignalState = 0 and then waits on it; without this the wait never blocks,
# the CRI ADX server threads tick ~2000 times a second instead of 60, and
# ADX's 20-second stall watchdog fires in well under a second.
export RECOMP_TITLE_KEVENTS="${RECOMP_TITLE_KEVENTS-1}"
# Draw on the host GPU (D3D11 back end) instead of the CPU rasteriser.
# RECOMP_GPU= bash run.sh goes back to the CPU path; RECOMP_GPU_SCALE=2..8
# raises the internal resolution.
export RECOMP_GPU="${RECOMP_GPU-d3d11}"
# Keep the back end's specialised pixel shaders between runs (one small file
# per combiner setup); RECOMP_GPU_SHADER_CACHE= bash run.sh compiles afresh.
export RECOMP_GPU_SHADER_CACHE="${RECOMP_GPU_SHADER_CACHE-shader_cache}"
# Controllers. JSRF links XAPI's own USB input stack, which drives the MCPX
# OHCI controllers directly, so it needs the toolkit's controller model
# (main.c calls xbox_OhciInit). CONTIG_AVOID_IMAGE keeps contiguous blocks
# out of the image's physical range: XPP builds its HCCA and descriptors at
# contiguous physical 0x82000, inside the image, and without this the model
# read them out of .text and the pad never enumerated.
export RECOMP_USB="${RECOMP_USB-1}"
export RECOMP_CONTIG_AVOID_IMAGE="${RECOMP_CONTIG_AVOID_IMAGE-1}"
# 128 MB RAM: with 64 the heap runs out loading the GG's Garage (see main.c).
export JSRF_RAM_MB="${JSRF_RAM_MB-128}"
# RECOMP_WATCHDOG_SECS=N dumps registers and the guest stack after N seconds
# and then EXITS (code 3) -- unconditionally: it is a timer, not a hang
# detector. Pass it only once the game has stopped, to see where it is.

if [[ -n "${SECS:-}" ]]; then
    timeout "$SECS" ./build/Release/jsrf_recomp.exe > run.out 2> run.err
else
    ./build/Release/jsrf_recomp.exe > run.out 2> run.err
fi
echo "exit=$? (124 = SECS timeout, 3 = watchdog; log in run.err)"
