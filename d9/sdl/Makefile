# `make test`  run the shared cases against the typing core, on this machine
# `make pak`   cross-build for the Brick in the NextUI tg5040 toolchain container
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest
PAK := D9 SDL.pak
# JetBrains Mono, the font the PocketJS app uses
FONT ?= ../../../pocketjs/assets/fonts/JetBrainsMono-Regular.ttf

test:
	cc -g -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined test.c -o test && ./test ../cases.txt

docker:
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)":/src -w /src $(IMAGE) make d9

# runs inside the container: CC and pkg-config sysroot come from the image's env; it has no SDL2_ttf.pc
d9: main.c screen.h d9.h
	$(CC) -O2 -Wall -Wextra -Wno-unused-function main.c -o $@ $$(pkg-config --cflags --libs sdl2) -lSDL2_ttf

# copy-ready NextUI pak: adb push "D9 SDL.pak" /mnt/SDCARD/Tools/tg5040/
pak: docker
	mkdir -p "$(PAK)"
	cp d9 launch.sh "$(PAK)/"
	cp "$(FONT)" "$(PAK)/font.ttf"
	cp "$(dir $(FONT))LICENSE-JetBrainsMono.txt" "$(PAK)/"

.PHONY: test docker pak
