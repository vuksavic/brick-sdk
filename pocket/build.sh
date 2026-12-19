#!/usr/bin/env bash
# PocketJS.pak: pocketjs's hello app for the Brick (programs/trimui-brick/hello).
#   ./build.sh            build into ./PocketJS.pak
#   ./build.sh --deploy   also push it to /mnt/SDCARD/Tools/tg5040/ over adb
set -euo pipefail
. "$(dirname "$0")/env.sh"
bun tools/pocket.ts compile --config programs/trimui-brick/hello/pocket.host.config.ts --output "$REPO/.pocket-build/trimui-brick/hello.pkb"
bun tools/trimui-brick.ts pak --package .pocket-build/trimui-brick/hello.pkb --out "$HERE/PocketJS.pak"
if [ "${1:-}" = "--deploy" ]; then adb push "$HERE/PocketJS.pak" /mnt/SDCARD/Tools/tg5040/ | tail -1; fi
