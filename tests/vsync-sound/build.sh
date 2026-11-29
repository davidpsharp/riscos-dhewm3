#!/bin/sh
# Builds vsyncsnd as a mixed program using !MesaLibs' shared SDL, EGL and OSMesa (no SDL of
# its own), in riscos-crossdev 1.14 with the riscos-mesa 20.3.5-26 devkit:
#   riscos/sdk.sh tests/vsync-sound/build.sh        (from the dhewm3 repository)
# Output: tests/vsync-sound/VsyncSnd/vsyncsnd,e1f (stripped ELF).
set -e
cd "$(dirname "$0")"
STUBS=$(arm-riscos-gnueabihf-gcc -print-file-name=mixed-stubs)
arm-riscos-gnueabihf-gcc -O2 -mfpu=vfpv3 -mfloat-abi=hard -Wall -I$RISCOS_DEVKIT/include \
  -I$RISCOS_DEVKIT/include/SDL2 -o vsyncsnd.elf vsyncsnd.c \
  -rdynamic -Wl,-rpath-link=$STUBS -L$RISCOS_DEVKIT/lib/shared \
  -lSDL2 -lEGL -lOSMesa -lMesaGPU -ldl -lm
arm-riscos-gnueabihf-strip -o VsyncSnd/vsyncsnd,e1f vsyncsnd.elf
rm vsyncsnd.elf
ls -l VsyncSnd/vsyncsnd,e1f
