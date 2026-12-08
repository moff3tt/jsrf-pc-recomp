# Debugging helpers

Run from the project root (they read `game/default.xbe` and `src/recomp/gen/recomp_funcs.h`).

- `prof.py <exe> <samples> <interval_s> [depth]` - samples every thread of the
  running process, walks host stacks (dbghelp + the Release PDB) and prints the
  most common stacks per thread. Recompiled guest functions show as `sub_XXXXXXXX`.
  e.g. `python tools/prof.py jsrf_recomp.exe 30 0.3 30`
- `xbe.py <xbe> <funcs.h> ret|<bytes> <addr>...` - `ret`: enclosing function and
  the instructions before a return address; `<bytes>`: disassemble that many
  bytes from the function containing each address.
- `callers.py <hexaddr>...` - direct call/jmp sites and raw pointer references to
  the given guest addresses.
- `history.py [--open]` - writes `tests/out/history.html` from every
  `tests/out/*/results.json`: pass/fail grid per case and run, trend charts
  (worst mark score, min fps, run time), latest commits and GPU. scenario.py
  refreshes it after each run; the Test Desk has a History button.
- `adxdec.c` / `build_adxdec.cmd` - offline ADX decoder (`adxdec in.adx [out.wav]`, prints length/loop/peak/rms); `adx_census.py` tabulates every BGM file.
