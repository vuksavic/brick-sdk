# `make test`        check the radio code, on this machine, without a dongle
# `make host`        build the app for this machine: ./radio-host FOLDER [RECORDING.cu8]
# `make deps`        get and build the driver and the decoders for this machine
# `make deps-brick`  the same for the Brick, in the NextUI tg5040 toolchain container
PAK := Radio.pak
FONT ?= ../fonts/JetBrainsMono-Regular.ttf
SHARED := ../d9/sdl
SOURCES := main.c dongle.h dsp.h decode.h record.h settings.h $(SHARED)/screen.h $(SHARED)/d9.h
FLAGS := -O3 -ffast-math -Wall -Wextra -Wno-unused-function
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest

test:
	cc -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -Ideps/host/include test.c -o test -lpthread -lm && ./test

radio-host: $(SOURCES)
	cc $(FLAGS) -Ideps/host/include main.c -o $@ deps/host/lib/librtlsdr.a deps/host/lib/libusb-1.0.a \
	  $$(pkg-config --cflags --libs sdl2) -lSDL2_ttf -lasound -lpthread -lm
host: radio-host

deps:
	./deps.sh fetch
	./deps.sh host

deps-brick:
	./deps.sh fetch
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)/..":/src -w /src/radio $(IMAGE) ./deps.sh brick

.PHONY: test host deps deps-brick
