# `make`       cross-build ./hello for the Brick inside the NextUI tg5040 toolchain container
# `make host`  native build ./hello-host for a desktop sanity check: ./hello-host 3
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest
SDL = $$(pkg-config --cflags --libs sdl2)

docker:
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)":/src -w /src $(IMAGE) make hello

# runs inside the container: CC and pkg-config sysroot come from the image's env
hello: main.c
	$(CC) -O2 -Wall $< -o $@ $(SDL)

host: main.c
	cc -O2 -Wall $< -o hello-host $(SDL)

# copy-ready NextUI pak: cp -r Hello.pak <SD>/Tools/tg5040/
pak: docker
	mkdir -p Hello.pak && cp hello launch.sh Hello.pak/

.PHONY: docker host pak
