# JSRF PC recomp

Jet Set Radio Future (USA, Xbox) statically recompiled to Windows 11 x64 with the
xboxrecomp toolkit. The toolkit lives next to this repo at `../xboxrecomp`
(branch `jsrf-bringup`, a fork of upstream). Game-specific code goes here; changes
to the runtime (kernel, APU, NV2A/D3D11, input) go in the toolkit.

## Build and run
- Full pipeline + build (~7 min, only after seeds/overrides change): `bash regen.sh`
- Rebuild after C changes in either repo: `cmake --build build --config Release`
  (cmake is not on PATH; regen.sh finds Visual Studio's copy. VS Build Tools 2026, x64.)
- Run: `bash run.sh` (`SECS=45 bash run.sh` to stop after 45 s). Any `RECOMP_*`
  switch can be set for one run as an env var; the switches are documented in
  `../xboxrecomp/docs/runtime/environment-variables.md`.
- Settings: env > `jsrf.ini` > `k_jsrf_defaults` in `src/main.c`. Every player-facing
  option is a jsrf.ini key shown in the launcher, never hardcoded.
- Scenario tests: `python tools/scenario.py` (pad movies).

## Logs
- `jsrf.log` (and `jsrf.prev.log`) is megabytes, mostly noise. Run
  `python tools/playlog.py <log>` first and read only its summary; then grep
  narrowly. Never read a whole log. The `log-triage` agent (Haiku) does log digs
  and code searches cheaply.
- Key tags: [MARK] (F12 + screenshot), [HITCH], [HANG], [CRASH], [APU], [GPU] (every ~10 s).

## Rules
- Faithful first: an addition goes in only if it keeps the game's soul and fits
  seamlessly, and always behind a launcher toggle. Vanilla behaviour is the default.
- Toolkit changes follow upstream norms: small focused commits/PRs, a test that fails
  on main where possible, opt-in switches, portable code, no game-specific hacks in
  the toolkit.
- Low tedium: automate anything repeated; the player's part is only playing and
  pressing hotkeys. Only game-stopping bugs block 1.0.
- Commit messages: imperative summary prefixed by area (`d3d11:`, `apu:`, `Launcher:`).
- Never commit game data, ISOs, texture dumps or logs.
