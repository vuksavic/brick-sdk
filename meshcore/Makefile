# `make test`  check the radio protocol and the saved chats, on this machine
# `make host`  build the app for this machine: ./meshcore-host FOLDER PORT, next to font.ttf and map.ttf
# `make pak`   cross-build for the Brick in the NextUI tg5040 toolchain container
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest
PAK := MeshCore.pak
FONT ?= ../fonts/JetBrainsMono-Regular.ttf
MAP_FONT := ../fonts/TerminusTTF-4.46.0.ttf
SHARED := ../d9/sdl

test:
	cc -g -Wall -Wextra -Werror -fsanitize=address,undefined test.c -o test -lm && ./test
	./map.py --test

host: meshcore-host
meshcore-host: main.c menu.h mesh.h keys.h chat.h reply.h map.h map_view.h $(SHARED)/leds.h $(SHARED)/screen.h $(SHARED)/d9.h
	cc -g -O1 -Wall -Wextra -Wno-unused-function -fsanitize=address,undefined main.c -o $@ $$(pkg-config --cflags --libs sdl2 SDL2_ttf) -lm

docker:
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)/..":/src -w /src/meshcore $(IMAGE) make meshcore

# runs inside the container: CC and pkg-config sysroot come from the image's env; it has no SDL2_ttf.pc
meshcore: main.c menu.h mesh.h keys.h chat.h reply.h map.h map_view.h $(SHARED)/leds.h $(SHARED)/screen.h $(SHARED)/d9.h
	$(CC) -O2 -Wall -Wextra -Wno-unused-function main.c -o $@ $$(pkg-config --cflags --libs sdl2) -lSDL2_ttf -lm

# copy-ready NextUI pak: adb push MeshCore.pak /mnt/SDCARD/Tools/tg5040/
pak: docker
	mkdir -p "$(PAK)"
	cp meshcore launch.sh "$(PAK)/"
	cp "$(FONT)" "$(PAK)/font.ttf"
	cp "$(MAP_FONT)" "$(PAK)/map.ttf"
	cp "$(dir $(FONT))LICENSE-JetBrainsMono.txt" "$(dir $(MAP_FONT))LICENSE-Terminus.txt" "$(PAK)/"

.PHONY: test host docker pak
