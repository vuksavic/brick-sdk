#!/usr/bin/env bash
# applets/Hacker News.pak and applets/GitHub.pak: each Pocket Applet's full-screen variant
# (512x384, 2x on the whole panel) as app.pkb, plus hosts.txt (the applet's declared hosts,
# the only ones its worker may fetch). Needs the applets checkout set up (bun run setup)
# with its Pocket Shell's PocketJS at the same trimui-brick contract as POCKETJS_DIR.
#   ./build-applets.sh [--deploy]
set -euo pipefail
. "$(dirname "$0")/env.sh"
APPLETS=$(cd "$APPLETS" && pwd)
SHELL_ROOT=$APPLETS/vendor/pocket-shell
cmp -s programs/trimui-brick/pocket.host.json "$SHELL_ROOT/vendor/pocketjs/programs/trimui-brick/pocket.host.json" \
  || { echo "the applets' PocketJS has another trimui-brick contract: update it to $REPO"; exit 1; }
(cd "$APPLETS" && bun tools/build.ts trimui-brick --apps hn,github)

for entry in "hn:Hacker News" "github:GitHub"; do
  id=${entry%%:*}; name=${entry#*:}
  pkb=$REPO/.pocket-build/trimui-brick/$id.pkb
  PAK="$HERE/applets/$name.pak"
  bun "$HERE/pocket-to-pkb.ts" "$SHELL_ROOT" "$APPLETS/dist/trimui-brick/$id-main.pocket" trimui-brick "$pkb"
  bun tools/trimui-brick.ts pak --package "$pkb" --out "$PAK"
  python3 -I -c 'import json,sys; print("\n".join(json.load(open(sys.argv[1]))["applet"].get("hosts", [])))' "$APPLETS/$id/pocket.app.json" > "$PAK/hosts.txt"
  echo "== $PAK: hosts $(tr '\n' ' ' < "$PAK/hosts.txt")"
  if [ "${1:-}" = "--deploy" ]; then adb push "$PAK" /mnt/SDCARD/Tools/tg5040/ | tail -1; fi
done
