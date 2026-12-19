# `make` cross-builds ./audiotest for the Brick in the NextUI tg5040 toolchain container.
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest
docker:
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)":/src -w /src $(IMAGE) make audiotest
audiotest: main.c
	$(CC) -O2 -Wall $< -o $@ $$(pkg-config --cflags --libs sdl2) -lm
.PHONY: docker
