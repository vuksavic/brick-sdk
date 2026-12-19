# `make test`  check the radio protocol and the saved chats, on this machine
# `make pak`   cross-build for the Brick in the NextUI tg5040 toolchain container
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest
PAK := MeshCore.pak
FONT ?= ../../pocketjs/assets/fonts/JetBrainsMono-Regular.ttf
SHARED := ../d9/sdl

test:
	cc -g -Wall -Wextra -Werror -fsanitize=address,undefined test.c -o test && ./test

docker:
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)/..":/src -w /src/meshcore $(IMAGE) make meshcore

# runs inside the container: CC and pkg-config sysroot come from the image's env; it has no SDL2_ttf.pc
meshcore: main.c mesh.h chat.h $(SHARED)/screen.h $(SHARED)/d9.h
	$(CC) -O2 -Wall -Wextra -Wno-unused-function main.c -o $@ $$(pkg-config --cflags --libs sdl2) -lSDL2_ttf

# copy-ready NextUI pak: adb push MeshCore.pak /mnt/SDCARD/Tools/tg5040/
pak: docker
	mkdir -p "$(PAK)"
	cp meshcore launch.sh "$(PAK)/"
	cp "$(FONT)" "$(PAK)/font.ttf"
	cp "$(dir $(FONT))LICENSE-JetBrainsMono.txt" "$(PAK)/"

.PHONY: test docker pak
