# `make test`        check the terminal, keys and fonts code, on this machine
# `make host`        build the app for this machine
# `make deps`        get and build the terminal library for this machine
# `make deps-brick`  the same for the Brick, with ssh, tmux, btop and pfetch, in the NextUI tg5040 toolchain container
# `make fonts`       get the fonts, into ttf/
# `make pak`         the app for the Brick, after deps-brick and fonts, in the same container
SHARED := ../d9/sdl
PAK := Terminal.pak
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest

test: test.c $(SHARED)/leds.h keys.h term.h shapes.h sshkeys.h
	cc -g -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined -Ideps/host/include -I$(SHARED) $$(pkg-config --cflags sdl2) test.c -o test \
	  deps/host/lib/libvterm.a -lutil && ./test

# runs from this folder: ./terminal-host /tmp ~/.ssh /tmp
terminal-host: main.c $(SHARED)/leds.h term.h keys.h glyphs.h shapes.h sshkeys.h $(SHARED)/screen.h $(SHARED)/d9.h
	cc -g -O2 -Wall -Wextra -Wno-unused-function -Ideps/host/include main.c -o $@ deps/host/lib/libvterm.a \
	  $$(pkg-config --cflags --libs sdl2) -lSDL2_ttf -lutil
host: terminal-host

docker:
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)/..":/src -w /src/terminal $(IMAGE) make terminal

# runs inside the container: CC and pkg-config sysroot come from the image's env; it has no SDL2_ttf.pc
terminal: main.c $(SHARED)/leds.h term.h keys.h glyphs.h shapes.h sshkeys.h $(SHARED)/screen.h $(SHARED)/d9.h
	$(CC) -O2 -Wall -Wextra -Wno-unused-function -Ideps/brick/include main.c -o $@ deps/brick/lib/libvterm.a \
	  $$(pkg-config --cflags --libs sdl2) -lSDL2_ttf -lutil

# copy-ready NextUI pak: adb push Terminal.pak /mnt/SDCARD/Tools/tg5040/
# With the Apple fonts from fonts.sh in it, it is for your own Brick only.
pak: docker
	rm -rf "$(PAK)"
	mkdir -p "$(PAK)/bin" "$(PAK)/fonts" "$(PAK)/licences"
	cp terminal launch.sh "$(PAK)/"
	cp ../fonts/JetBrainsMono-Regular.ttf "$(PAK)/font.ttf"
	cp ttf/*.ttf "$(PAK)/fonts/"
	cp $(addprefix deps/brick/bin/,ssh scp sftp ssh-keygen ssh-agent ssh-add tmux btop pfetch) "$(PAK)/bin/"
	cp -r deps/brick/share etc "$(PAK)/"
	cp ../LICENSE ../fonts/LICENSE-JetBrainsMono.txt ttf/LICENSE-*.txt "$(PAK)/licences/"
	for p in libvterm/LICENSE openssh/LICENCE openssl/LICENSE.txt ncurses/COPYING libevent/LICENSE tmux/COPYING btop/LICENSE; do \
	  cp deps/src/$$p "$(PAK)/licences/$$(dirname $$p).txt" || exit 1; done

deps:
	./deps.sh fetch
	./deps.sh host

deps-brick:
	./deps.sh fetch
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)/..":/src -w /src/terminal $(IMAGE) ./deps.sh brick

fonts:
	./fonts.sh

.PHONY: test host docker pak deps deps-brick fonts
