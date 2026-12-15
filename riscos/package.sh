#!/bin/sh
# RISC OS port, copyright David Sharp 2026. GPL-3.0 (see dhewm3/COPYING.txt).
# Makes build/riscos/app/!dhewm3 from build/riscos/dhewm3 and the launcher, in the doom3-riscos
# image:
#   riscos/sdk.sh riscos/package.sh
# !RunImage is the launcher (icon bar, demo download); dhewm3 is the game, started by Game.
# The unstripped ELFs stay in build/ for ro-run dump --elf.
set -e
cd /work
riscos/launcher/build.sh >/dev/null
A=build/riscos/app/!dhewm3
rm -rf "$A"
mkdir -p "$A"
cp -r riscos/app/!dhewm3/. "$A"/
# the game: a mixed program (Mesa from !MesaLibs), so it stays an ELF file (&E1F), stripped;
# !SharedLibs runs it
arm-riscos-gnueabihf-strip -o "$A/dhewm3,e1f" build/riscos/dhewm3
cp build/launcher/launcher,ff8 "$A/!RunImage,ff8"
cp "$RISCOS_DEVKIT/riscos/PThrTicker,ffa" "$A/"
# riscos-mesa's DAClamp (lifts RISC OS 5's 128 MB cap on dynamic areas; Game runs it, as
# !MesaLibs' !Boot does)
cp "$RISCOS_DEVKIT/riscos/!MesaLibs/DAClamp,ffc" "$A/"
# the GPL-3 licence text, which the binary is distributed under
cp dhewm3/COPYING.txt "$A/COPYING,fff"
# USBJoystick (game pads), which !Run loads if !System hasn't it, and its licence
cp riscos/usbjoystick/USBJoystick,ffa "$A/"
{ printf 'Licences of the other software in !dhewm3 (the game itself: COPYING)\n\n'
  printf 'USBJoystick 0.26 (Richard Walker, gitlab.riscosopen.org/rwalker/usbjoystick)\n\n'
  cat riscos/usbjoystick/LICENSE; } > "$A/Licences,fff"
ls -l "$A"
