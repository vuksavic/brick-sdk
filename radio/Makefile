# `make test`        check the radio code, on this machine, without a dongle
# `make deps`        get and build the driver and the decoders for this machine
# `make deps-brick`  the same for the Brick, in the NextUI tg5040 toolchain container
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest

test:
	cc -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -Ideps/host/include test.c -o test -lpthread -lm && ./test

deps:
	./deps.sh fetch
	./deps.sh host

deps-brick:
	./deps.sh fetch
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)/..":/src -w /src/radio $(IMAGE) ./deps.sh brick

.PHONY: test deps deps-brick
