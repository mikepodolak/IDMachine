#!/bin/sh
# Build IDMachine with fm1-base (the submodule in base/, with felucca-bsp in base/bsp):
#   ./build.sh pulse              pulse/build/idmachine-pulse.fwsc (a development build)
#   ./build.sh scape --host       the host simulator (plain cc, no toolchain): scape/build/host/
#   ./build.sh pulse --web        the browser emulator (emcc): pulse/build/emu/
# The firmware needs JieLi's toolchain (JIELI_TOOLCHAIN) and the AC79 SDK (AC79_SDK): base/README.md.
set -eu
cd "$(dirname "$0")"
[ -f base/tools/build.py ] || git submodule update --init --recursive
role="${1:?usage: ./build.sh pulse|scape [--host|--web|--release X.Y]}"
shift
exec python3 base/tools/build.py "$role" "$@"
