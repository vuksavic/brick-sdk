# `make` cross-builds ./fbcast for the Brick inside the NextUI tg5040 toolchain container.
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest

docker:
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)":/src -w /src $(IMAGE) make fbcast

# runs inside the container; Allwinner Cedar encoder headers + libs come from the SDK sysroot
fbcast: fbcast.c
	$(CC) -O2 -Wall $< -o $@ -I$(SYSROOT)/usr/include/allwinner/include -lvencoder -lMemAdapter -lVE -lcdc_base

.PHONY: docker
