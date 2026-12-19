#!/usr/bin/env bash
# "D9 PocketJS.pak": the D9 typing screen as a PocketJS app for the Brick.
#   ./build.sh            build into "./D9 PocketJS.pak"
#   ./build.sh --deploy   also push it to /mnt/SDCARD/Tools/tg5040/ over adb
set -euo pipefail
D9=$(cd "$(dirname "$0")" && pwd)
. "$D9/../../pocket/env.sh"
# An app outside the pocketjs checkout cannot find solid-js without this.
ln -sfn "$REPO/node_modules" "$D9/node_modules"
bun tools/pocket.ts compile --config "$D9/pocket.host.config.ts" --output "$REPO/.pocket-build/trimui-brick/d9.pkb"
bun tools/trimui-brick.ts pak --package .pocket-build/trimui-brick/d9.pkb --out "$D9/D9 PocketJS.pak"
if [ "${1:-}" = "--deploy" ]; then adb push "$D9/D9 PocketJS.pak" /mnt/SDCARD/Tools/tg5040/ | tail -1; fi
