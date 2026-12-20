#!/usr/bin/env bash
# Gets what the PocketJS, MicroTS and applet builds need, at versions known to work together:
#   .tools/bun-1.4.2     the bun that PocketJS pins
#   ../pocketjs          PocketJS with the Brick program (or POCKETJS_DIR)
#   ../pocket-applets    Pocket Applets with the Brick as a device (or POCKET_APPLETS_DIR)
# Run it once. Folders that exist are left as they are: delete one to get it again.
# Needs an x86-64 Linux computer with the packages listed in ../README.md.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
POCKETJS=${POCKETJS_DIR:-$HERE/../../pocketjs}
APPLETS=${POCKET_APPLETS_DIR:-$HERE/../../pocket-applets}
BUN=$HERE/../.tools/bun-1.4.2
FORK=https://github.com/vuksavic/pocketjs.git
POCKETJS_AT=b0091acf84332a6fb157d3864815ec2cfa9e15f1 # branch feat/trimui-brick, pocket-nexus/pocketjs#778
APPLETS_AT=443d243cfcceae27a67f36097a8cd2e972a07c21

for tool in git curl unzip rustup uv; do
  command -v $tool >/dev/null || { echo "setup: $tool is missing, see Requirements in README.md"; exit 1; }
done

# Every folder is made under another name first, so a failed run leaves nothing half done in place.
if [ ! -e "$BUN" ]; then
  rm -rf "$BUN.partial" && mkdir -p "$BUN.partial"
  curl -fsSL -o "$BUN.partial/bun.zip" https://github.com/oven-sh/bun/releases/download/bun-v1.4.2/bun-linux-x64.zip
  echo "36368faef7527875d5ffa52e53cd48021741f2a83eb6208a8dd64068d422a913  $BUN.partial/bun.zip" | sha256sum -c --quiet
  unzip -q "$BUN.partial/bun.zip" -d "$BUN.partial" && rm "$BUN.partial/bun.zip"
  mv "$BUN.partial" "$BUN"
fi
PATH="$(cd "$BUN/bun-linux-x64" && pwd):$PATH"

if [ ! -e "$POCKETJS" ]; then
  rm -rf "$POCKETJS.partial"
  git clone -q "$FORK" "$POCKETJS.partial"
  git -C "$POCKETJS.partial" checkout -q -B feat/trimui-brick $POCKETJS_AT
  bun install --cwd "$POCKETJS.partial" --frozen-lockfile
  mv "$POCKETJS.partial" "$POCKETJS"
fi

if [ ! -e "$APPLETS" ]; then
  new=$APPLETS.partial
  rm -rf "$new"
  git clone -q https://github.com/pocket-nexus/applets.git "$new"
  git -C "$new" checkout -q -b brick $APPLETS_AT
  git -C "$new" apply "$HERE/applets-brick.patch"
  git -C "$new" submodule --quiet update --init vendor/pocket-shell
  git -C "$new/vendor/pocket-shell" submodule --quiet update --init vendor/pocketjs
  # Pocket Shell's own PocketJS does not know the Brick yet
  git -C "$new/vendor/pocket-shell/vendor/pocketjs" fetch -q "$FORK" $POCKETJS_AT
  git -C "$new/vendor/pocket-shell/vendor/pocketjs" checkout -q FETCH_HEAD
  bun install --cwd "$new" --frozen-lockfile
  bun install --cwd "$new/vendor/pocket-shell/vendor/pocketjs" --frozen-lockfile
  (cd "$new" && bun tools/setup.ts)
  mv "$new" "$APPLETS"
fi

# the Rust version is pinned in pocketjs/rust-toolchain.toml
(cd "$POCKETJS" && rustup toolchain install && rustup target add aarch64-unknown-linux-gnu wasm32-unknown-unknown)
uv tool install -q cargo-zigbuild --with ziglang
echo "setup: done. Connect the Brick over USB for the first build: pocket/build.sh"
