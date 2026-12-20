# Sourced by the pak build scripts. Puts bun 1.4.2 (pocketjs pins it) and zig on PATH,
# finds the checkouts and enters pocketjs:
#   POCKETJS_DIR        pocketjs, branch feat/trimui-brick (default ../../pocketjs)
#   POCKET_APPLETS_DIR  pocket-nexus/applets with applets-brick.patch (default ../../pocket-applets)
# The first build pulls the Brick's libraries for the linker, so connect it over USB once.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
[ -d "${POCKETJS_DIR:-$HERE/../../pocketjs}" ] || { echo "run pocket/setup.sh first"; exit 1; }
REPO=$(cd "${POCKETJS_DIR:-$HERE/../../pocketjs}" && pwd)
APPLETS=${POCKET_APPLETS_DIR:-$HERE/../../pocket-applets}
ZIG=$(find "$(uv tool dir)/cargo-zigbuild" -name zig -type f -perm -u+x | head -1)
export PATH="$HERE/../.tools/bun-1.4.2/bun-linux-x64:$(dirname "$ZIG"):$HOME/.local/bin:$PATH"
cd "$REPO"
[ -e .pocket-build/trimui-brick/libs/libGLESv2.so ] || bun tools/trimui-brick.ts libs
