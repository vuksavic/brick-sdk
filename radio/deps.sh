#!/usr/bin/env bash
# Gets and builds what the Radio app needs, at versions known to work together:
#   ./deps.sh fetch   the sources, into deps/src, on a computer with git, autoconf, automake and libtool
#   ./deps.sh host    build them for this computer, into deps/host
#   ./deps.sh brick   build them for the Brick, into deps/brick, inside the toolchain container: make deps-brick
# Sources that exist are left as they are: delete deps/src/NAME to get one again.
set -euo pipefail
cd "$(dirname "$0")"

get() { # name, address, commit
  [ -e "deps/src/$1" ] && return
  rm -rf "deps/src/$1.partial" && mkdir -p "deps/src/$1.partial"
  git -C "deps/src/$1.partial" init -q
  git -C "deps/src/$1.partial" fetch -q --depth 1 "$2" "$3"
  git -C "deps/src/$1.partial" checkout -q FETCH_HEAD
  [ ! -e "deps/src/$1.partial/bootstrap.sh" ] || (cd "deps/src/$1.partial" && ./bootstrap.sh) # libusb: makes configure
  mv "deps/src/$1.partial" "deps/src/$1"
}

cmake_program() { # name, the program inside the build folder, options...
  local name=$1 program=$2
  shift 2
  cmake -S "src/$name" -B "$OUT/build/$name" -DCMAKE_BUILD_TYPE=Release "$@"
  cmake --build "$OUT/build/$name" -j"$(nproc)" --target "$(basename "$program")"
  cp "$OUT/build/$name/$program" "$OUT/bin/"
}

case ${1:-} in
fetch)
  get libusb https://github.com/libusb/libusb.git d52e355daa09f17ce64819122cb067b8a2ee0d4b # 1.0.27
  get rtl-sdr https://gitea.osmocom.org/sdr/rtl-sdr.git 797f8143266d983c56d8f35d2d442527529dd8a5 # 2.0.3, knows the V4
  get rtl_433 https://github.com/merbanan/rtl_433.git c0db48eb3ea6ee58c41a312520aeb40193ebb438
  get multimon-ng https://github.com/EliasOenal/multimon-ng.git 4b396ad966dc4169f584d57db9ff69d8fec9a430
  exit ;;
host) CC=cc AR=ar CROSS= ;;
brick) CROSS="--host=$($CC -dumpmachine)" AR=${CC%gcc}ar ;; # CC and CMAKE_TOOLCHAIN_FILE come from the image
*) sed -n '2,6s/^# //p' "$0"; exit 1 ;;
esac

cd deps
OUT=$PWD/$1
rm -rf "$OUT" && mkdir -p "$OUT"/{bin,lib,include,build/libusb}

(cd "$OUT/build/libusb" && "$OUT/../src/libusb/configure" $CROSS CC="$CC" --prefix="$OUT" --disable-udev --enable-static \
  --disable-shared && make -j"$(nproc)" install)

# The driver's own CMake files always make a shared library, and that fails with a static libusb.
SDR=src/rtl-sdr FLAGS="-O2 -DDETACH_KERNEL_DRIVER=1 -Isrc/rtl-sdr/include -I$OUT/include/libusb-1.0"
for f in librtlsdr tuner_e4k tuner_fc0012 tuner_fc0013 tuner_fc2580 tuner_r82xx; do
  $CC $FLAGS -c $SDR/src/$f.c -o "$OUT/build/$f.o"
done
$AR rcs "$OUT/lib/librtlsdr.a" "$OUT"/build/*.o
cp $SDR/include/rtl-sdr.h $SDR/include/rtl-sdr_export.h "$OUT/include/"
$CC $FLAGS -I$SDR/src/convenience $SDR/src/rtl_test.c $SDR/src/convenience/convenience.c -o "$OUT/bin/rtl_test" \
  "$OUT/lib/librtlsdr.a" "$OUT/lib/libusb-1.0.a" -lpthread -lrt -lm

cmake_program rtl_433 src/rtl_433 -DENABLE_RTLSDR=OFF -DENABLE_SOAPYSDR=OFF -DENABLE_OPENSSL=OFF
cmake_program multimon-ng multimon-ng -DX11_SUPPORT=OFF -DPULSE_AUDIO_SUPPORT=OFF -DSDL3_SCOPE=OFF
rm -rf "$OUT/build"
echo "deps: built $(ls "$OUT/bin" | tr '\n' ' ')in deps/$1"
