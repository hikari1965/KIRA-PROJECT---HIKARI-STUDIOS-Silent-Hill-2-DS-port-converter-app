#!/bin/bash
# build_engine.sh : compiles the DS engine -> builder/bin/arm9.elf (+ arm7.elf and ndstool of BlocksDS). Needs BlocksDS; no game data goes in.
#   BLOCKSDS_ENV=/path/to/env.sh engine/build_engine.sh
set -e; cd "$(dirname "$0")"; [ -z "$BLOCKSDS_ENV" ] || source "$BLOCKSDS_ENV"; [ -n "$BLOCKSDS" ] || { echo "Set BLOCKSDS (see the README)"; exit 1; }
O=../builder/bin; mkdir -p "$O"; printf empty > /tmp/kira_empty.txt; D=$(mktemp -d); rm -rf build
make NAME=KIRA_ENGINE NITROFSDIR="$D" BUILDDIR=build/app SOURCEDIRS="source kira" INCLUDEDIRS="source kira" "EXTRA_DEFINES=-DHDK_FPS=30 -DHDK_GAME -DKIRA_NUM=${KNUM:-0} -ffile-prefix-map=$BLOCKSDS=blocksds -ffile-prefix-map=$PWD=engine" > build.log 2>&1 || { grep -E "error|\*\*\*" build.log; exit 1; }
cp build/KIRA_ENGINE.elf "$O/arm9.elf"; cp "$BLOCKSDS/sys/arm7/main_core/arm7_maxmod.elf" "$O/arm7.elf"; cp "$BLOCKSDS/tools/ndstool/ndstool" "$O/"; "${ARM_PREFIX:-$BLOCKSDS/../../../toolchain/gcc-arm-none-eabi/bin/arm-none-eabi-}strip" "$O/arm9.elf"
rm -rf KIRA_ENGINE.nds "$D"; ls -l "$O"
