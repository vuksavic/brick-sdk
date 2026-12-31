#!/usr/bin/env bash
# Gets and builds what the Terminal app needs, at versions known to work together:
#   ./deps.sh fetch   the sources and two finished programs, into deps/src
#   ./deps.sh host    libvterm for this computer, into deps/host
#   ./deps.sh brick   everything for the Brick, into deps/brick, inside the toolchain container: make deps-brick
# Sources that exist are left as they are: delete deps/src/NAME to get one again.
set -euo pipefail
cd "$(dirname "$0")"
PAK=/mnt/SDCARD/Tools/tg5040/Terminal.pak # where ssh looks for its settings, and scp for ssh

get() { # name, address, SHA-256
  [ -e "deps/src/$1" ] && return
  rm -rf "deps/src/$1.partial" && mkdir -p "deps/src/$1.partial"
  curl -sSfL -o "deps/src/$1.tar.gz" "$2"
  echo "$3  deps/src/$1.tar.gz" | sha256sum -c --quiet
  tar xf "deps/src/$1.tar.gz" -C "deps/src/$1.partial" --no-same-owner --strip-components="${4:-1}"
  mv "deps/src/$1.partial" "deps/src/$1"
}

vterm() { # its Makefile wants libtool, and these files are all there is
  for t in src/libvterm/src/encoding/*.tbl; do perl -CSD src/libvterm/tbl2inc_c.pl "$t" > "${t%.tbl}.inc"; done
  for f in src/libvterm/src/*.c; do
    $CC -O2 -std=c99 -Isrc/libvterm/include -Isrc/libvterm/src -c "$f" -o "$OUT/build/$(basename "$f").o"
  done
  $AR rcs "$OUT/lib/libvterm.a" "$OUT"/build/*.o
  cp src/libvterm/include/*.h "$OUT/include/"
}

ssh_programs() {
  mkdir "$OUT/build/openssl" "$OUT/build/openssh"
  (cd "$OUT/build/openssl" && "$SRC/openssl/Configure" linux-aarch64 no-shared no-tests no-apps no-docs no-engine no-module \
    --prefix="$OUT" --libdir=lib --openssldir="$PAK/etc" CC="$CC" AR="$AR" RANLIB="${AR%ar}ranlib" &&
    make -j"$(nproc)" build_libs && make install_dev)
  # without zlib: compression is off by default, and the Brick's zlib is from 2013
  (cd "$OUT/build/openssh" && "$SRC/openssh/configure" "$CROSS" CC="$CC" AR="$AR" LIBS="-ldl -lpthread" --with-ssl-dir="$OUT" --without-zlib \
    --sysconfdir="$PAK/etc" --bindir="$PAK/bin" --libexecdir="$PAK/bin" --with-default-path="$PAK/bin:/usr/bin:/bin" &&
    make -j"$(nproc)" ssh scp sftp ssh-keygen ssh-agent ssh-add && cp ssh scp sftp ssh-keygen ssh-agent ssh-add "$OUT/bin/")
}

tmux_program() {
  mkdir "$OUT/build/ncurses" "$OUT/build/libevent" "$OUT/build/tmux"
  (cd "$OUT/build/libevent" && "$SRC/libevent/configure" "$CROSS" CC="$CC" --prefix="$OUT" --disable-shared --disable-openssl \
    --disable-samples --disable-libevent-regress && make -j"$(nproc)" install) &
  (cd "$OUT/build/ncurses" && "$SRC/ncurses/configure" "$CROSS" CC="$CC" --prefix="$OUT" --enable-widec --without-cxx \
    --without-cxx-binding --without-ada --without-progs --without-tests --without-manpages --without-debug --disable-db-install \
    --with-default-terminfo-dir=/usr/share/terminfo --with-terminfo-dirs="/usr/share/terminfo:$PAK/share/terminfo" \
    --enable-pc-files --with-pkg-config-libdir="$OUT/lib/pkgconfig" && make -j"$(nproc)" libs && make install.libs install.includes) &
  wait %1 && wait %2
  # YACC: configure asks for it, but the archive has the file it would make
  (cd "$OUT/build/tmux" && PKG_CONFIG_LIBDIR="$OUT/lib/pkgconfig" YACC=true "$SRC/tmux/configure" "$CROSS" CC="$CC" --sysconfdir="$PAK/etc" --disable-utf8proc \
    CPPFLAGS="-I$OUT/include -I$OUT/include/ncursesw" LDFLAGS="-L$OUT/lib" && make -j"$(nproc)" && cp tmux "$OUT/bin/")
}

case ${1:-} in
fetch)
  H=https://github.com
  get libvterm $H/neovim/libvterm/archive/refs/tags/v0.3.3.tar.gz \
    0babe3ab42c354925dadede90d352f054aa9c4ae6842ea803a20c9741e172e56
  get openssl $H/openssl/openssl/releases/download/openssl-3.5.10/openssl-3.5.10.tar.gz \
    809c73022dfbda5dc7c6c6908cb838d59cbbace61c02f4e6b5cbf0b3c456ca03
  get openssh https://cdn.openbsd.org/pub/OpenBSD/OpenSSH/portable/openssh-10.7p2.tar.gz \
    16f91007ae0b9730bafaa2d5f2ecf085e03e815d2c4283c325b4bfbb20d12460 # signature checked on 2026-12-31
  get ncurses https://ftp.gnu.org/gnu/ncurses/ncurses-6.6.tar.gz \
    355b4cbbed880b0381a04c46617b7656e362585d52e9cf84a67e2009b749ff11
  get libevent $H/libevent/libevent/releases/download/release-2.1.13-stable/libevent-2.1.13-stable.tar.gz \
    f7e9383b8c0baa81b687e5b5eecc01beefaf1b19b64151d95ed61647fe7a315c
  get tmux $H/tmux/tmux/releases/download/3.8b/tmux-3.8b.tar.gz \
    689bbbcd98b9c70fdca7b40227548ee4d55bf158899a29e9002bdbe011e10e88
  get btop $H/aristocratos/btop/releases/download/v1.4.8/btop-aarch64-unknown-linux-musl.tar.gz \
    95328e26ab08f42033af26628e2d169206a5a420f35669ce17459ef85114c14c 2
  get pfetch $H/Gobidev/pfetch-rs/releases/download/v3.1.1/pfetch-linux-musl-aarch64.tar.gz \
    17dd4209609a027491eb91f3c63e33ce3a77826b97597d1b951d19252eb63e06 0
  mkdir -p deps/terminfo
  infocmp -x tmux-256color | tic -x -o deps/terminfo - # the Brick has xterm-256color, but not this one
  exit ;;
host) CC=cc AR=ar ;;
brick)
  CROSS="--host=$($CC -dumpmachine)" AR=${CC%gcc}ar # CC comes from the image
  unset CROSS_COMPILE ;; # as well, and OpenSSL would put it before CC
*) sed -n '2,6s/^# //p' "$0"; exit 1 ;;
esac

cd deps
SRC=$PWD/src OUT=$PWD/$1
rm -rf "$OUT" && mkdir -p "$OUT"/{bin,lib,include,build,share/locale}
vterm
[ "$1" = brick ] || exit 0

ssh_programs > "$OUT/build/ssh.log" 2>&1 & SSH=$!
tmux_program > "$OUT/build/tmux.log" 2>&1 & TMUX_BUILD=$!
wait $SSH || { tail -20 "$OUT/build/ssh.log"; exit 1; }
wait $TMUX_BUILD || { tail -20 "$OUT/build/tmux.log"; exit 1; }
cp src/btop/bin/btop src/pfetch/pfetch "$OUT/bin/"
mkdir "$OUT/share/btop" && cp -r src/btop/themes "$OUT/share/btop/"
cp -r terminfo "$OUT/share/"
cp -r /usr/lib/locale/C.utf8 "$OUT/share/locale/C.UTF-8" # tmux needs a UTF-8 locale, and the Brick has none
"${AR%ar}strip" "$OUT"/bin/{ssh,scp,sftp,ssh-keygen,ssh-agent,ssh-add,tmux}
