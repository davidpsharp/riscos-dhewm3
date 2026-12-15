# RISC OS port, copyright David Sharp 2026. GPL-3.0 (see dhewm3/COPYING.txt).
# CMake toolchain for dhewm3 on RISC OS 5 (ARMv7 + NEON: RoMac, RISC OS on Linux, Pi 2 and
# later): riscos-crossdev's toolchain file plus the riscos-mesa devkit's SDL2 and OpenAL.
include($ENV{RCD_DIR}/cmake/riscos.cmake)

# RISC OS traps unaligned accesses; the compiler never generates them by default.
set(CMAKE_C_FLAGS_INIT "-mfpu=neon -mfloat-abi=hard -mtune=cortex-a72 -fstack-clash-protection")
set(CMAKE_CXX_FLAGS_INIT "-mfpu=neon -mfloat-abi=hard -mtune=cortex-a72 -fstack-clash-protection -include ${CMAKE_CURRENT_LIST_DIR}/compat/riscos_compat.h")

set(_devkit $ENV{RISCOS_DEVKIT})
# A mixed program (riscos-crossdev docs/MIXED.md, the devkit's docs/porting/mixed.md):
# UnixLib, libstdc++, SDL and OpenAL linked in, but Mesa (libEGL, libOSMesa and libMesaGPU, the
# Pi 4's GPU driver) loaded from !MesaLibs, so that a newer !MesaLibs reaches the game without a
# new build. riscos.cmake links every program -static: -rdynamic instead makes it mixed.
# libMesaGPU is used only where RISC3D has loaded V3DRender; RISC3D decides, not the program.
execute_process(COMMAND ${CMAKE_C_COMPILER} -print-file-name=mixed-stubs
  OUTPUT_VARIABLE _mixed_stubs OUTPUT_STRIP_TRAILING_WHITESPACE)
# The toolchain links -static unless -rdynamic is given, so riscos.cmake's -static goes, and
# -rdynamic goes on the game's link line with the shared libraries (SDL2_LIBRARY): on a link
# with no shared library (CMake's compiler checks) ld 2.30 crashes.
set(CMAKE_EXE_LINKER_FLAGS_INIT "")
# SDL and OpenAL Soft: !MesaLibs' shared libSDL2-2.0.so.0 and libopenal.so.1 (riscos-mesa 20.3.5-28
# or later), so Andy's SDL fixes reach the game without a new build. SDL 2.32.10 with his RISC OS
# drivers, which carry this port's own changes (icon bar menu, app directory, pointer, window
# position). The shared OpenAL plays through the shared SDL, so there's one SDL. D3_STATIC links
# the devkit's static SDL and OpenAL and Mesa in, for comparisons.
set(_sdl_lib ${_devkit}/lib/libSDL2.a)
set(_sdl_inc ${_devkit}/include/SDL2)
set(SDL2_INCLUDE_DIR ${_sdl_inc} CACHE PATH "")
if(DEFINED ENV{D3_STATIC})
  # for comparison: Mesa linked in, as before (riscos/build.sh with D3_STATIC=1 and B=...)
  set(SDL2_LIBRARY "-static;${_sdl_lib};${_devkit}/lib/libEGL.a;${_devkit}/lib/libOSMesa.a;-Wl,-u,riscos_mesa_gpu;${_devkit}/lib/libMesaGPU.a;stdc++;${_devkit}/lib/libz.a;m" CACHE STRING "")
  set(OPENAL_LIBRARY ${_devkit}/lib/libopenal.a CACHE FILEPATH "")
else()
  set(SDL2_LIBRARY "-rdynamic;-Wl,-rpath-link=${_mixed_stubs};-L${_devkit}/lib/shared;-lSDL2;-lEGL;-lOSMesa;-lMesaGPU;-ldl;${_devkit}/lib/libz.a;m" CACHE STRING "")
  set(OPENAL_LIBRARY ${_devkit}/lib/shared/libopenal.so CACHE FILEPATH "")
endif()
set(OPENAL_INCLUDE_DIR ${_devkit}/include CACHE PATH "")
