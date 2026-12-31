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
  get multimon-ng https://github.com/EliasOenal/multimon-ng.git 4b396ad966dc4169f584d57db9ff69d8fec9a430 # and multimon-ng.patch
  get welle.io https://github.com/AlbrechtL/welle.io.git 13563f4c022ed515ef0587927ca7d89d77ab5ca2 # its receiver, for dab.cpp
  git -C deps/src/multimon-ng apply --reverse --check ../../../multimon-ng.patch 2>/dev/null ||
    git -C deps/src/multimon-ng apply ../../../multimon-ng.patch
  exit ;;
host) CC=cc CXX=c++ AR=ar CROSS= ;;
brick) CROSS="--host=$($CC -dumpmachine)" AR=${CC%gcc}ar CXX=${CC%gcc}g++ ;; # CC and CMAKE_TOOLCHAIN_FILE come from the image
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

# welle.io's receiver without its programs, and with the FFT, AAC and MP2 decoders it brings along
W=src/welle.io/src DAB="$OUT/build/dab" MP2=src/welle.io/src/libs/mpg123
mkdir "$DAB"
INCLUDE="-I$W -I$W/backend -I$W/various -I$W/input -I$W/libs/fec -I$W/libs/kiss_fft -I$MP2 -I$W/libs/faad2 -I$W/libs/faad2/include"
INCLUDE="$INCLUDE -I$W/libs/faad2/libfaad -I$W/libs/faad2/libfaad/codebook"
FLAGS="-O3 -w -DKISSFFT -DOPT_GENERIC -DDABLIN_AAC_FAAD2 -DHAVE_CONFIG_H $INCLUDE"
{
  for f in $W/libs/kiss_fft/kiss_fft.c $W/libs/faad2/libfaad/*.c $W/libs/fec/{decode_rs,encode_rs,init_rs}_char.c \
    $MP2/{compat,compat_str,parse,frame,format,dct64,equalizer,id3,icy,icy2utf8,optimize,readers,tabinit,libmpg123,index}.c \
    $MP2/{layer1,layer2,layer3,dither,feature,synth,synth_real,ntom,synth_8bit,synth_s32,stringbuf}.c; do
    echo "$CC -std=gnu99 -Wno-error=incompatible-pointer-types $FLAGS -c $f -o $DAB/c_$(basename "$f").o"
  done
  for f in $W/backend/*.cpp $W/various/{fft,profiling}.cpp ../dab.cpp; do
    echo "$CXX -std=c++14 $FLAGS -c $f -o $DAB/$(basename "$f").o"
  done
} | xargs -P"$(nproc)" -d '\n' -n1 sh -c
$CXX "$DAB"/*.o -o "$OUT/bin/radio-dab" -static-libstdc++ -static-libgcc -lpthread -lm -ldl

rm -rf "$OUT/build"
echo "deps: built $(ls "$OUT/bin" | tr '\n' ' ')in deps/$1"
