# `make test`        check the terminal, keys and fonts code, on this machine
# `make host`        build the app for this machine
# `make deps`        get and build the terminal library for this machine
# `make deps-brick`  the same for the Brick, with ssh, tmux, btop and pfetch, in the NextUI tg5040 toolchain container
# `make fonts`       get the fonts, into ttf/
# `make pak`         the app for the Brick, after deps-brick and fonts, in the same container
SHARED := ../d9/sdl
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest

test: test.c keys.h term.h
	cc -g -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined -Ideps/host/include -I$(SHARED) test.c -o test \
	  deps/host/lib/libvterm.a -lutil && ./test

deps:
	./deps.sh fetch
	./deps.sh host

deps-brick:
	./deps.sh fetch
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)/..":/src -w /src/terminal $(IMAGE) ./deps.sh brick

fonts:
	./fonts.sh

.PHONY: test deps deps-brick fonts
