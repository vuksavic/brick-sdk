#!/usr/bin/env bash
# Gets the fonts and converts them to TrueType, into ttf/. Needs Python with fonttools, brotli and pillow, and unzip.
# Fonts that exist are left as they are. Monaco, Menlo, SF Mono and Courier belong to Apple: for your own Brick only,
# do not pass on ttf/ or a pak made with it.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p ttf
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
MAC=https://waybackmac.com/assets/fonts

get() { # file, address, SHA-256
  curl -sSfL -o "$TMP/$1" "$2"
  echo "$3  $TMP/$1" | sha256sum -c --quiet
}

mac() { # name, address, SHA-256
  [ ! -e "ttf/$1.ttf" ] || return 0
  get "$1.woff2" "$MAC/$2.woff2" "$3"
  python3 -I - "$TMP/$1.woff2" "ttf/$1.ttf" <<'PY'
import sys
from fontTools.ttLib import TTFont
from fontTools.varLib.instancer import instantiateVariableFont
font = TTFont(sys.argv[1])
if "fvar" in font:  # SF Mono comes as one file for all weights
    font = instantiateVariableFont(font, {a.axisTag: 400 if a.axisTag == "wght" else a.defaultValue for a in font["fvar"].axes})
for table in font["cmap"].tables:  # the two Monacos keep the character codes of the old Mac OS
    if table.cmap.get(0xB0) == "char176":
        table.cmap = {ord(bytes([c]).decode("mac_roman")): name for c, name in table.cmap.items() if c < 256}
font.flavor = None
font.save(sys.argv[2])
PY
}

mac Monaco-9 os8/Monaco-9 4f1901b2d70fa80d5f0ee2fdb154f0446a65604f52dd50aa92039569e37f389f
mac Monaco-12 os8/Monaco-12 7565197c2f57be6d3f0d97d8334405dfdc8b759773699c8254e7e01a0d1ade99
mac Menlo sequoia/Menlo-Regular e2dc565323782eca0cdcc2ff19329de07b0b2458e87d9a5882840f2442205879
mac SFMono sequoia/SFNSMono d46c2e5704918acd473e04fc6e8321a0131e9610c1639f0a9c7421f510fa9541
mac Courier sequoia/Courier-Regular 1f5498e2521904cacedb6c6be020f6b946d83fe3a84fea06dcbc925ebf8f7269

if [ ! -e ttf/ProFont-9.ttf ]; then
  get profont.zip 'https://tobiasjung.name/downloadfile.php?file=profont-x11.zip' \
    99ab6ba0e48ea3cba2dee2bb0e1fafe0a4d60541ebc1a47a7cbdffee552c9ca7
  unzip -q "$TMP/profont.zip" -d "$TMP"
  python3 -I pixels.py "$TMP/profont-x11/ProFont_r400-11.pcf" 11 "ProFont 9" ttf/ProFont-9.ttf
  cp "$TMP/profont-x11/LICENSE" ttf/LICENSE-ProFont.txt
fi

if [ ! -e ttf/GohuFont-8.ttf ]; then
  G=https://raw.githubusercontent.com/hchargois/gohufont/cc36b8c9fed7141763e55dcee0a97abffcf08224
  get gohu.bdf $G/gohufont-uni-11.bdf c6bbb02937c17a98c94b25c5f09d69a515473a7c666a81218a596f161f233ccc
  get gohu.txt $G/COPYING-LICENSE 692c3716088eaccf137737165ae0a93365547d62a2caad9d094114675494b3b2
  python3 -I pixels.py "$TMP/gohu.bdf" 11 "GohuFont 8" ttf/GohuFont-8.ttf
  cp "$TMP/gohu.txt" ttf/LICENSE-GohuFont.txt
fi

if [ ! -e ttf/SauceCodePro.ttf ]; then
  get sauce.tar.xz https://github.com/ryanoasis/nerd-fonts/releases/download/v3.5.1/SourceCodePro.tar.xz \
    50ead7bb7addce27cf4b55f4fffb669b5f1899fece675fad623a2a75a478c8c7
  tar xf "$TMP/sauce.tar.xz" -C "$TMP"
  cp "$TMP/SauceCodeProNerdFontMono-Regular.ttf" ttf/SauceCodePro.ttf
  cp "$TMP/LICENSE.txt" ttf/LICENSE-SauceCodePro.txt
fi
ls -1 ttf
