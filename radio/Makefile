# `make deps`        get and build the driver and the decoders for this machine
# `make deps-brick`  the same for the Brick, in the NextUI tg5040 toolchain container
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest

deps:
	./deps.sh fetch
	./deps.sh host

deps-brick:
	./deps.sh fetch
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)/..":/src -w /src/radio $(IMAGE) ./deps.sh brick

.PHONY: deps deps-brick
