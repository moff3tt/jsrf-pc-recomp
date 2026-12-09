JET SET RADIO FUTURE - PC PORT
==============================

A native Windows version of Jet Set Radio Future (Xbox, 2002). The game's
original code was translated ahead of time ("statically recompiled") into a
normal 64-bit Windows program, so it runs without an emulator and draws with
Direct3D 11.

This download contains NO game files. You need your own copy of the game:
Jet Set Radio Future, USA release, for the original Xbox.

This is an early test build. Expect bugs, and please report them (see
"Reporting a bug" below).

This is a fan project, not affiliated with or endorsed by SEGA.


WHAT YOU NEED
-------------
- Windows 10 or 11, 64-bit
- A graphics card that supports Direct3D 11 (any card from the last ten years)
- The Microsoft Visual C++ Redistributable (x64). Most PCs already have it. If
  the game says VCRUNTIME140.dll is missing, install it from Microsoft:
  https://aka.ms/vs/17/release/vc_redist.x64.exe
- Your own Jet Set Radio Future (USA) disc, as a disc image (an .iso file)
- A controller is recommended (any Xbox-style pad); keyboard and mouse work too


INSTALL
-------
1. Unzip this folder anywhere you can write to (not inside Program Files).
2. Extract the files from your disc image into the "game" folder, using a
   tool such as extract-xiso or xdvdfs. When you are done, this file must
   exist:   game\default.xbe
   (next to the game's other files and folders, such as Media).
3. Double-click "JSRF Launcher.exe".

Windows may warn that the program is from an unknown publisher, because the
build is not signed. Click "More info", then "Run anyway".

To check you have the right version of the game: the SHA-1 checksum of
default.xbe is 86ffb4081ffb1a8a5da2e03d3838382ce31d7ae8. Other regions and
revisions are not supported yet.


PLAYING
-------
Pick your settings in the launcher and press PLAY. The launcher saves them in
jsrf.ini in this folder; you never need to edit that file by hand. The first
few minutes can hitch now and then while graphics shaders are prepared; later
runs reuse them.

While playing:
  F11 or Alt+Enter   switch between window and fullscreen
  F12                take a screenshot (saved in the "screenshots" folder)
  Hold Esc           quit (tap Esc = the Start button)
  Hold Back + Start  quit, on a controller (for 1 second)

Keyboard and mouse (default layout): WASD move, Space jump, Shift boost,
E trick, Q turn around, left mouse button spray, right mouse button lock-on,
hold the middle mouse button to look around, Tab = Back. Every key can be
changed on the launcher's Controls tab.

Your saves are kept in %LOCALAPPDATA%\xboxrecomp (paste that into the
Explorer address bar to open it). Back that folder up before trying a new
build.


LAUNCHER OPTIONS
----------------
Hover over any option in the launcher for a short explanation.

Tab       Option                 What it does
--------  ---------------------  ---------------------------------------------
Graphics  Preset                 Sets the next three together for a steady
                                 60 frames per second (fps)
          Resolution scale       Internal resolution, as a multiple of the
                                 original 640x480. The main cost on the
                                 graphics card: 2 for integrated graphics,
                                 3-4 for a mid-range card
          Anti-aliasing          Smooths jagged edges: MSAA (multisample
                                 anti-aliasing) is cleanest, SMAA (subpixel
                                 morphological anti-aliasing) is cheap
          Anisotropic filtering  Sharper surfaces seen at an angle. Cheap
          Sharpening             Sharpens the finished picture, 0 = off
          CRT filter             Scanlines like an old tube (CRT) television
          V-sync                 On can remove tearing; the game stays 60 fps
          Graphics card          Which card a laptop with two should use
          Texture pack           Optional replacement textures; empty = the
                                 originals
Display   Mode                   Window, borderless fullscreen or exclusive
                                 fullscreen
          Resolution, Refresh    Window size or fullscreen mode
          rate, Monitor
          Widescreen 16:9        Off = the original 4:3 picture with side bars
          Wider view (Hor+)      On = see more of the world at the sides
                                 (menus stay 4:3); off = stretch the picture
          HDR                    High dynamic range output; needs HDR switched
                                 on in Windows for that display
Audio     Music pack             Optional folder of music you made from your
                                 own albums; empty = the game's music
          Sound quality          Improved = cleaner highs; faithful = sounds
                                 like the original's emulated mixer
          Reverb                 The echo heard in the sewer stages
Controls  Keyboard, mouse,       Layout, mouse sensitivity, invert Y, and
          bindings               every key binding

"Renderer: cpu" on the Graphics tab is a slow debugging mode; leave it on gpu.


REPORTING A BUG
---------------
Known problems are listed here; please check them first:
  https://github.com/moff3tt/jsrf-pc-recomp/issues

1. When you see the problem in game, press F12. That saves a screenshot and
   marks the moment in the log.
2. Quit the game, then open a new report (a free GitHub account is needed):
   https://github.com/moff3tt/jsrf-pc-recomp/issues/new/choose
   and pick "Bug report". It asks where it happened, your graphics card and
   Windows version.
3. Attach jsrf.log from this folder (and jsrf.prev.log if the problem was in
   the run before), plus the F12 screenshot from the "screenshots" folder.
   Each run renames the last jsrf.log to jsrf.prev.log, so attach the logs
   before playing again.

Please never attach game files or disc images.

BUILD.txt names the exact build you have; the version is also in the window
title and on the first line of jsrf.log.


LICENCES
--------
See the LICENSES folder. The recompilation toolkit is xboxrecomp
(https://github.com/sp00nznet/xboxrecomp); the Jet Set font in the launcher is
credited in launcher_assets\CREDITS.txt.
