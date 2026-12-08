# Scenario tests

Short, repeatable stretches of play that are replayed from a known save to
catch regressions in rendering, input, loading and performance. Each run
starts the game, replays recorded pad input and compares screenshots with
reference images. It also reads the log for fatal errors and frame-rate
drops, then writes a report page.

```sh
py -3 tools/scenario.py list                 # scenarios, their saves and references
py -3 tools/scenario.py run                  # all of them (about 4 min each)
py -3 tools/scenario.py run load_99th --video
py -3 tools/scenario.py run --env RECOMP_GPU_CULL=0   # what does a switch break?
```

Results go to `tests/out/<time>/report.html`. The page shows pass or fail,
each mark's reference, actual and difference image, fps in 10-second windows,
log problems and, with `--video`, a video of the run.

## How it stays in step

The recompiled game is not deterministic. Loading takes as long as it takes,
and audio and the GPU run on their own threads, so input replayed by time
alone drifts. Input is therefore keyed by the game's own frame count, and a
movie is split into short segments joined by **waits**:

- `N wait NAME`: the pad is held neutral until the screen matches
  `ref/NAME.png`. The runner screenshots about three times a second and
  creates `sync/NAME`. Frames after a wait count from the moment it is met.
- `N mark NAME`: a screenshot is taken and compared with `ref/NAME.png`.

Put waits on screens that hold still (menus, the disclaimer, a level just
after it loads, with nobody touching the pad), and marks wherever something
should be checked.

## Files

| Path | What | In git |
|---|---|---|
| `tests/scenarios/<name>/scenario.json` | save, timeouts, thresholds | yes |
| `tests/scenarios/<name>/movie.pad` | the input (format: xboxrecomp `src/usb/pad_movie.h`) | yes |
| `tests/scenarios/<name>/ref/*.png` | reference screens | **no** (game images) |
| `tests/scenarios/scenario.ini` | pinned settings for every run (stands in for `jsrf.ini`) | yes |
| `tests/saves/<save>/UDATA, TDATA` | save library: each run gets a fresh copy | **no** |
| `tests/out/` | run output | **no** |

Your own saves in `%LOCALAPPDATA%\xboxrecomp` are never used or changed:
every run points `RECOMP_SAVE_DIR` at a copy.

## Making a scenario

1. Put a save in the library: play to the spot, save in-game, then
   `py -3 tools/scenario.py save-import my_save`. This copies
   `%LOCALAPPDATA%\xboxrecomp\UDATA` and `TDATA`.
2. Record: `py -3 tools/scenario.py record my_scenario --save my_save`, then
   play with a pad. Press **F8** for a checkpoint (a wait) on a still screen,
   with your hands off the pad, and **F7** for a mark. Each one saves its
   reference image. Close the window to finish.
3. Calibrate: `py -3 tools/scenario.py calibrate my_scenario`. This replays
   the scenario three times and sets each mark's thresholds from the
   differences between good runs.
4. Edit `scenario.json`: add a description, an `fps_min`, and looser wait
   thresholds for screens with moving parts.

A script can drive a recording too. Pass `--live FILE` and append lines such
as `a:150` or `lup:3000` to `FILE`. Write a name into
`tests/scenarios/<name>/movie.pad.wait` (or `.mark`) to place a checkpoint
or mark.

`bless NAME` re-makes the references from a run, after an intended change
in what the game looks like. Use `--keep-waits` to sync on the existing
wait references and replace only the marks.

## Thresholds

A mark passes when both of these are within their limits:

- **threshold**: the mean absolute difference of the two screens at 160x120
  (0 means the same, 1 means opposite).
- **tile**: the same difference for the worst 10x10 tile.

The tile limit catches a small wrong area that the whole-screen mean would
average away. For example, with face culling off (`RECOMP_GPU_CULL=0`, the
old dark-skaters bug), the 99th Street map's worst tile went from 0.000 to
0.38. Lower quality settings (`RECOMP_GPU_SCALE=1`, AA off) still pass.

## Cases (Test Desk)

A scenario can carry a `"case"` block (type bug/regression/area/system, title,
area, chapter, severity, expected, actual, status open/fixed, created) and
`"settings": "own"|"pinned"`. Own-settings cases replay with `settings.ini`, a
copy of your `jsrf.ini` made at record time; keyboard/mouse are forced off and
the display windowed on replay. `notes.md` holds the steps.

    python tools/scenario.py new NAME --type bug --title "..." (--current | --save SAVE)
    python tools/scenario.py record NAME      # F8 checkpoint, F7 mark, F12 bug moment
    python tools/scenario.py run NAME         # failed case reruns once; pass = FLAKY
    python tools/scenario.py bless NAME       # new refs; an open bug becomes fixed
    python tools/scenario.py export NAME      # recorded/report.md, GitHub-ready
    python tools/scenario.py list --json

`recorded/` (system.json, record.log, F12 shots) is gitignored.

## Test Desk

`JSRF Test Desk.cmd` opens a window over these commands (`tools/test_desk.ps1`):
case list, case form, and buttons for New, Save case, Record, Run, Run all,
Bless (asks first), Open report/folder and Export bug report (copied to the
clipboard). Each action runs `tools/scenario.py` in the background.

A wait can be `"free": true` in `scenario.json` `waits`: it is released at once
with no picture, so a checkpoint during live gameplay does not delay the input
after it. Keep recordings short (menus, then under about 20 s of play): long
free-skating recordings drift from the original path on replay.
