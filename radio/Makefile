# `make test`        check the radio code, on this machine, without a dongle
# `make host`        build the app for this machine: ./radio-host FOLDER [RECORDING.cu8]
# `make deps`        get and build the driver and the decoders for this machine
# `make deps-brick`  the same for the Brick, in the NextUI tg5040 toolchain container
# `make pak`         the app for the Brick, after deps-brick, in the same container
PAK := Radio.pak
FONT ?= ../fonts/JetBrainsMono-Regular.ttf
SHARED := ../d9/sdl
SOURCES := main.c dongle.h dsp.h tuner.h decode.h record.h settings.h $(SHARED)/screen.h $(SHARED)/d9.h
FLAGS := -O3 -ffast-math -Wall -Wextra -Wno-unused-function
IMAGE := ghcr.io/loveretro/tg5040-toolchain:latest

# once with the checks for bad memory use, once built the way the app is, at the same time
test:
	cc -g -O1 -Wall -Wextra -Werror -fsanitize=address,undefined -Ideps/host/include test.c -o test -lpthread -lm
	cc $(FLAGS) -Ideps/host/include test.c -o test-app -lpthread -lm
	./test & ./test-app && wait $$!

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

docker:
	docker run --rm -u $$(id -u):$$(id -g) -v "$(CURDIR)/..":/src -w /src/radio $(IMAGE) make radio

# runs inside the container: CC and pkg-config sysroot come from the image's env; it has no SDL2_ttf.pc
radio: $(SOURCES)
	$(CC) $(FLAGS) -Ideps/brick/include main.c -o $@ deps/brick/lib/librtlsdr.a deps/brick/lib/libusb-1.0.a \
	  $$(pkg-config --cflags --libs sdl2) -lSDL2_ttf -lasound -lpthread -lm

# copy-ready NextUI pak: adb push Radio.pak /mnt/SDCARD/Tools/tg5040/
pak: docker
	mkdir -p "$(PAK)/licences"
	cp radio deps/brick/bin/rtl_433 deps/brick/bin/multimon-ng deps/brick/bin/radio-dab launch.sh "$(PAK)/"
	cp "$(FONT)" "$(PAK)/font.ttf"
	cp "$(dir $(FONT))LICENSE-JetBrainsMono.txt" ../LICENSE "$(PAK)/licences/"
	for p in libusb rtl-sdr rtl_433 multimon-ng welle.io; do cp deps/src/$$p/COPYING "$(PAK)/licences/$$p.txt" || exit 1; done
	sed -n 's/^  get //p' deps.sh > "$(PAK)/licences/SOURCES.txt"
	cp multimon-ng.patch dab.cpp "$(PAK)/licences/"

.PHONY: test host deps deps-brick docker pak
