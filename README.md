# Jet Set Radio Future — PC port (static recompilation)

A native Windows build of *Jet Set Radio Future* (Xbox, 2002), made by
statically recompiling the game's original code into C with the
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) toolkit. The game runs as
an ordinary x86-64 program, with no emulator and no interpreter, and draws
through Direct3D 11.

**This repository contains no game code and no game assets.** You need your
own copy of the game. `setup.sh` reads your disc image and recompiles the game
on your machine. Nothing from the disc is ever uploaded, committed or
distributed.

## What it adds over the original

- 60 fps and higher internal resolution (1x to 8x of 640x480)
- Anti-aliasing (MSAA 2x/4x/8x, SMAA) and anisotropic filtering
- 16:9 widescreen that shows more of the world at the sides (Hor+), with menus
  and HUD kept at 4:3
- Windowed, borderless and exclusive fullscreen, at any resolution or monitor
- Optional replacement texture packs (HD upscales), built locally from your
  own copy of the game

All of these are player settings in `jsrf.ini`, which is written with defaults
on the first run.

## Status

Playable: boot, menus, the Garage, the tutorial and levels, with saves, audio
and an XInput controller (any Xbox-style pad). It is a work in progress, so expect bugs. Please
report them in Issues, with your `run.err` log attached.

## Requirements

- Windows 10 or 11, x64, and a Direct3D 11 graphics card
- **Jet Set Radio Future (USA)**, as a disc image (`.iso`) you made yourself.
  `setup.sh` checks `default.xbe` against this SHA-1:
  `86ffb4081ffb1a8a5da2e03d3838382ce31d7ae8`. Other regions and revisions are
  different builds and are not supported yet.
- Visual Studio 2022 or later (Community or Build Tools) with the
  *Desktop development with C++* workload. It includes CMake.
- Python 3 (the `py` launcher) with `pip install capstone pefile numpy`
- Git for Windows (the scripts run in Git Bash)
- A controller is recommended

## Building

```bash
# The toolkit and this project side by side. Until the JSRF changes are
# merged upstream, use the branch that carries them:
git clone -b jsrf-bringup https://github.com/moff3tt/xboxrecomp.git
git clone https://github.com/moff3tt/jsrf-pc-recomp.git
cd jsrf-pc-recomp

# Unpack your disc image into game/, check it, recompile and build.
# The first run takes several minutes.
bash setup.sh /path/to/JetSetRadioFuture.iso

# Play
bash run.sh
```

`run.sh` runs `build/Release/jsrf_recomp.exe` from the project folder and
writes its log to `run.err`. After changing anything under `src/` or
`config/`, run `bash regen.sh` to rebuild.

## Settings

`jsrf.ini` is created in the project folder (the working directory) on the first run. Every line in it is
commented. The main ones:

| Section | Key | Meaning |
|---|---|---|
| `[graphics]` | `resolution_scale` | Internal resolution as a multiple of 640x480 (1-8, or `auto`) |
| | `anti_aliasing` | `off`, `smaa`, `msaa2`/`msaa4`/`msaa8`, or e.g. `msaa4+smaa` |
| | `anisotropic_filtering` | 0, 2, 4, 8 or 16 |
| | `texture_pack` | Folder of replacement textures, or empty |
| `[display]` | `mode` | `windowed`, `borderless` or `exclusive` |
| | `widescreen` / `hor_plus` | 16:9 output, and whether it widens the view or stretches it |
| `[input]` | `keyboard` | Use the keyboard as a controller |

F11 or Alt+Enter switches between a window and fullscreen while playing.

## How it works

The toolkit disassembles the game's `default.xbe`, lifts every function to C,
and links the result against a replacement for the Xbox kernel, GPU (NV2A),
audio (MCPX APU) and USB. This project contains only what is specific to JSRF:

- `src/main.c`: entry point, the settings JSRF needs, and crash/hang diagnostics
- `src/jsrf_overrides.c`, `src/recomp_manual.c`: hand-written replacements for
  the few functions that need them
- `config/seed_functions.json`: function addresses the disassembler cannot
  find by itself (found at runtime)
- `tools/`: debugging helpers and the texture pack builder

## Credits

- [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz and
  contributors: the recompiler and runtime this is built on
- [xemu](https://github.com/xemu-project/xemu): used as a reference for how
  the hardware behaves. No xemu code is in this repository.
- [SMAA](https://github.com/iryoku/smaa) (MIT), vendored in the toolkit
- [Jet Set font](https://www.dafont.com/jet-set.font) by Captain Falcon
  (listed as 100% Free), used by the launcher: `launcher_assets/`
- Developed with AI assistance ([Claude Code](https://claude.com/claude-code)).
  The commits that used it are marked with a `Co-Authored-By` line.

## Legal

This is an unofficial fan project. It is not affiliated with, endorsed by or
connected to SEGA or Smilebit. *Jet Set Radio Future* and its characters, art,
music and code belong to their respective owners. This repository holds only
original code under the [MIT licence](LICENSE), plus the launcher's Jet Set
font files, which are Captain Falcon's (see Credits). It cannot run without a copy of
the game that you supply yourself. Please buy the game; don't ask for or share
disc images.
