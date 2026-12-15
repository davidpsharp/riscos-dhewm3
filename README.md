# riscos-dhewm3

Doom 3 for RISC OS 5: a port of [dhewm3](https://github.com/dhewm/dhewm3) 1.5.5 (the GPL
Doom 3 engine), for the Raspberry Pi 4. It draws with the Pi 4's GPU through Andrew Youll's
RISC3D.

![Doom 3 in an 800x600 window on a Raspberry Pi 4: the Mars City hangar](docs/images/pi4-hangar.png)

*dhewm3 in a window on a Raspberry Pi 4 (RISC OS 5.30, RISC3D 0.22), Mars City hangar.*

Home page: https://davidsharp.com/riscos/doom3/
Contact (questions, bug reports): https://davidsharp.com/contact/ or this repository's issues.

**Status (version 0.2.5, 29 November 2026; in testing):** the free demo and the full game both play.
- **Raspberry Pi 4 (RISC OS 5.30, RISC3D 0.34 with V3DRender 0.47):** in an 800x600 window the
  full game plays at about 19 fps at the start of Mars City (0.2.4, with Mesa linked in: about 11): on a Pi the launcher gives the GPU a 1 GB buffer area and uses smaller textures,
  so it needs about 700 MB of free memory (a 2 GB or bigger Pi 4; tested on 4 GB). See
  [docs/full-game-gpu-buffers.md](docs/full-game-gpu-buffers.md). Shadows are off at first on
  a Pi 4 (about 16.5 instead of 25 fps with them); a Shadows tick in the icon bar menus turns
  them on, even mid-game.
- **RISC OS on Linux** (RISC3D's Linux3D driver): not yet tried.

**Game data:** none is included. The icon bar launcher downloads id Software's free Doom 3 demo on
request, checks it and shows id's licence. To play the full game, buy Doom 3 (Steam or GOG: the
original Doom 3, not BFG Edition) and copy its `base` folder (pak000 to pak008) into `!dhewm3`;
`!Help` says how.

How the full game's GPU memory problem was found and fixed is in
[docs/full-game-gpu-buffers.md](docs/full-game-gpu-buffers.md).

## Download
From the home page, from PackMan (package dhewm3), or from this repository's Releases page:
`dhewm3-riscos-<version>.zip`, a RISC OS zip (types kept by SparkFS, !SparkPlug or Info-ZIP
UnZip) holding `!dhewm3`. It needs RISC OS 5 on ARMv7 or later, SharedUnixLibrary and
ARMEABISupport, and in `!Boot.Resources` !MesaLibs 20.3.5-28 or later, !SharedLibs and, on a Pi 4,
RISC3D 0.34 or later. PackMan (0.9.8 or later) installs them, from Andy Youll's source and
riscos.info's.

## Building
GCCSDK cross-compiler in Docker (image `doom3-riscos-28`: riscos-crossdev 1.14 with riscos-mesa's
20.3.5-28 devkit). The game loads Mesa, SDL 2 and OpenAL Soft from !MesaLibs, or links them in with
`D3_STATIC=1`). Build the image with `docker build --platform linux/amd64 -t doom3-riscos-28 riscos/docker`.
- `riscos/sdk.sh riscos/build.sh`: the game;
- `riscos/sdk.sh riscos/package.sh`: the app, in `build/riscos/app/!dhewm3`.

## Layout
- `dhewm3/`: dhewm3 upstream (505c5c8) with the port's changes (marked `__riscos__` or
  "RISC OS port").
- `riscos/`: the build, the app, the launcher (`riscos/launcher`), SDL 2 patches, icons.
- `tests/`: d3gltest (GL feature checks), V3DRender test patches and logs, probes.
- `docs/`: the plan and the RISC3D reports.

## Licences
dhewm3 is GPL-3.0 (see `dhewm3/COPYING.txt`), with id Software's additional terms. The
launcher and port code are under the same licence. Files that are new in the port carry
"RISC OS port, copyright David Sharp 2026" in their first line; `dhewm3/SOURCE-riscos` lists
the dhewm3 files it changed. The V3DRender test patches in `tests/v3drender` are
GPL-2.0-or-later, as V3DRender is. Doom 3's data is id Software's and isn't distributed here.
