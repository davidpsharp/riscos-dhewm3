# vsyncsnd: SDL's vsync wait in a desktop window, with sound threads

A small test for riscos-mesa's SDL (20.3.5-25 on), no game data needed. It stands in for a game
in a desktop window: OpenGL drawing with a fixed CPU cost (`-w` ms) and GPU cost (`-g` blended
full-window layers) a frame; an SDL audio callback mixing `-v` voices; and dhewm3's "async"
sound thread as it is (60 ticks a second on a fixed timetable, `-a` ms of work each under a
mutex the main thread also takes, `usleep` then a short busy wait). It runs phases of vsync
(swap interval 1/0) and sound (on/off) and prints each one's frame rate, its frames of 80 ms or
more, and the longest gaps between audio callbacks and async ticks.

It links !MesaLibs' shared SDL, EGL and OSMesa, so it tests the SDL there as it is.

## Running it

Copy `VsyncSnd` to the Pi (types: `Run` Obey, `vsyncsnd` ELF &E1F, `PThrTicker` module) and
double-click `Run`; after the phases (20 s each by default) the results are in `Results`.
Needs !SharedLibs and !MesaLibs 20.3.5-26 or later in !Boot.Resources (PackMan), and RISC3D.
Options go after `*Obey VsyncSnd.Run`, for example the run below:

    *Obey VsyncSnd.Run -t 15 -w 10 -g 60 -a 4 -v 96 11 10 01 00 11

Phases are pairs `VS`: vsync 0/1, sound 0/1. Keys while it runs: V and S toggle, Escape quits.

## What it showed (Pi 4, RISC OS 5.30, RISC3D 0.34, V3DRender 0.47, MesaLibs 20.3.5-26)

800x600 window on a 1280x800 16-bit desktop, with the options above:

| vsync | sound | fps | longest audio callback gap |
|---|---|---|---|
| on | on | 38.3, 38.8 (repeat) | 70, 76 ms |
| on | off | 44.7 | - |
| off | on | 45.6 | 56 ms |
| off | off | 46.0 | - |

Either alone costs almost nothing; both together lose about 16%. dhewm3 (Doom 3) shows the
same interaction far worse: in the full game's Mars City canteen it averaged 22 fps with 630
frames of 80 ms or more in two minutes with vsync and sound on, against 39.5 fps and 2 such
frames with vsync off, and 31.9 fps and 41 with sound off. A sampling profile there put a third
of the samples in SDL's `RISCOS_PollWimpUntil` (Wimp_PollIdle) and libEGL's OS_Byte vsync wait.

With lighter loads (`-w 20`, no GPU layers) the test shows nothing but the usual rounding of
the frame rate to 60/n by vsync.

## Building

    riscos/sdk.sh tests/vsync-sound/build.sh

(riscos-crossdev 1.14 with the riscos-mesa 20.3.5-26 devkit: the dhewm3 port's Docker image.)
