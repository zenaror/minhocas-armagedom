#!/bin/sh
# Portability evidence without hardware: (1) build and test the core with clang,
# (2) cross-compile it for the Vita CPU with the VitaSDK toolchain (compile only;
# no device or MCP is touched). Usage: tools/portability_check.sh WORKDIR
set -eu
here=$(cd "$(dirname "$0")/.." && pwd)
work=${1:?usage: portability_check.sh WORKDIR}
mkdir -p "$work/clang" "$work/vita"
cmake -S "$here" -B "$work/clang" -G Ninja -DARTILLERY_BUILD_PC=OFF -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_BUILD_TYPE=Release >/dev/null
ninja -C "$work/clang" >/dev/null
ctest --test-dir "$work/clang" --output-on-failure | tail -3
vita=${VITASDK:-$HOME/Tools/vitasdk}/bin
for f in world replay audio resources menu controls camera music sprites; do
    "$vita/arm-vita-eabi-g++" -std=c++17 -O2 -Wall -Wextra -Wpedantic -ffp-contract=off \
        -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -I"$here/src" -c "$here/src/$f.cpp" -o "$work/vita/$f.o"
done
"$vita/arm-vita-eabi-size" "$work"/vita/*.o
