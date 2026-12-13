# RISC OS port, copyright David Sharp 2026. GPL-3.0 (see dhewm3/COPYING.txt).
# Cross-build environment for dhewm3 on RISC OS 5 (ARMv7, Raspberry Pi):
# riscos-crossdev 1.14 (GCCSDK GCC 10.2, UnixLib 5.0.3.12) with riscos-mesa's
# 20.3.5-28 devkit in place of the one it carries: Mesa OpenGL 2.1
# in software, the GPU through RISC3D (libMesaGPU for a native Pi 4), SDL 2.32.10
# with Andy's RISC OS drivers (the port's own patches are in it from -27), OpenAL Soft, zlib.
#   docker build --platform linux/amd64 -t doom3-riscos-28 riscos/docker
FROM ghcr.io/adyoull/riscos-crossdev:1.14
ARG MESA_DEVKIT=20.3.5-28
ARG MESA_DEVKIT_SHA256=d659c4e99b91d1c6ea5da1ef51eaa7e625e965c08be9b52597eba79912b37591
RUN curl -fsSL -o /tmp/devkit.tgz \
      https://github.com/adyoull/riscos-mesa/releases/download/v$MESA_DEVKIT/riscos-mesa-devkit-$MESA_DEVKIT.tgz \
 && echo "$MESA_DEVKIT_SHA256  /tmp/devkit.tgz" | sha256sum -c - \
 && rm -rf /opt/riscos-crossdev/devkit/env \
 && mkdir /opt/riscos-crossdev/devkit/env \
 && tar xzf /tmp/devkit.tgz -C /opt/riscos-crossdev/devkit/env --strip-components=1 \
 && rm /tmp/devkit.tgz \
 && grep -q "$MESA_DEVKIT" /opt/riscos-crossdev/devkit/env/VERSION \
 && test -f /opt/riscos-crossdev/devkit/env/lib/libMesaGPU.a
WORKDIR /work
