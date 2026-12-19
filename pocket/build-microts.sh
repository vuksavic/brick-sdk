#!/usr/bin/env bash
# MicroTS Lab.pak: pocketjs's apps/solid-aot-lab compiled by MicroTS to Rust and linked into
# the program (no JavaScript engine on the device).
#   ./build-microts.sh [--deploy]
set -euo pipefail
. "$(dirname "$0")/env.sh"
bun tools/trimui-brick.ts pak --aot apps/solid-aot-lab/trimui-brick.host.config.ts --out "$HERE/MicroTS Lab.pak"
if [ "${1:-}" = "--deploy" ]; then adb push "$HERE/MicroTS Lab.pak" /mnt/SDCARD/Tools/tg5040/ | tail -1; fi
