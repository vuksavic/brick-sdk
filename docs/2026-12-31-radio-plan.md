# Radio Implementation Plan

AI agents: follow the `superpowers:executing-plans` skill or `superpowers:subagent-driven-development`, one task at
a time. Tick each box when its step is done.

**Goal:** `Radio.pak`, one Brick app that shows who is sending on 433 MHz and is also a general receiver, for the
RTL-SDR Blog V3 and V4.

**Architecture:** Four headers without drawing code (`dongle.h`, `dsp.h`, `decode.h`, `record.h`) and `main.c` with the
threads, the sound and the screens. `rtl_433` and `multimon-ng` run as child processes fed through pipes. The app also
runs on the laptop, with the V3 or with a raw file in its place.

**Tech Stack:** C (gcc 8.3 in the tg5040 image, the system `cc` on the laptop), SDL2, SDL2_ttf, ALSA, `librtlsdr`,
`libusb`.

**Spec:** `2026-12-31-radio-design.md`

## Global Constraints

- Pins: `librtlsdr` `797f8143266d983c56d8f35d2d442527529dd8a5` (2.0.3, which knows the V4),
  `rtl_433` `c0db48eb3ea6ee58c41a312520aeb40193ebb438`, `multimon-ng` `4b396ad966dc4169f584d57db9ff69d8fec9a430`,
  `libusb` 1.0.27 `d52e355daa09f17ce64819122cb067b8a2ee0d4b`.
- `librtlsdr` and `libusb` are linked statically, libc is not: static programs stop on the Brick with
  `FATAL: kernel too old`.
- Sample rates: 433 view 250000 or 960000, receiver 960000, pagers 970200. The driver refuses 300001 to 900000.
- The receiver tunes the dongle 240 kHz above the wanted frequency.
- Gray only, from `d9/sdl/screen.h`. Typing only through D9. Screen texts exactly as in the spec.
- Files go to the folder given as the first argument, `/mnt/SDCARD/Radio` on the Brick.
- `make test` builds with `-Wall -Wextra -Werror -fsanitize=address,undefined`, like the other apps.
- Commits: Conventional Commits, all lower case, on the branch `feat/radio`. No Claude attribution.
- Tasks 1 to 8 need no Brick. Cross-building needs Docker: `sudo systemctl start docker`.

## Review Focus

1. **Tuning a V3 across 24 MHz and back:** gain and sample rate must survive the tuner reset. Test in Task 2.
2. **The dongle is pulled out while recording:** the file is closed and playable, the app waits for the dongle.
   Test in Task 6, by hand in Task 9.
3. **The clock is wrong or two recordings start in the same second:** nothing is overwritten. Test in Task 6.
4. **A decode for a burst we did not find** (too weak, or two at once): it still gets a row. Test in Task 5.
5. **Nonsense typed as a frequency** (empty, letters, `9999`): the old frequency stays. Test in Task 4.

---

### Task 1: Driver and decoders for both machines

**Files:** Create `radio/deps.sh`, `radio/Makefile`. Modify `.gitignore`.

**Interfaces:** Produces `radio/deps/{host,brick}/` with `bin/rtl_test`, `bin/rtl_433`, `bin/multimon-ng`,
`lib/librtlsdr.a`, `lib/libusb-1.0.a`, `include/rtl-sdr.h`. `make deps` builds `host`, `make deps-brick` builds
`brick` in the container.

- [ ] **Step 1:** Write `deps.sh host|brick`. It clones into `deps/src/` at the pins and skips what is there, making each
  folder under a `.partial` name first, as `pocket/setup.sh` does. It fetches on the laptop, and runs `libusb`'s `bootstrap.sh` there, so the
  container needs neither network nor autotools. These builds worked on the laptop on 2026-12-31:
  - `libusb`: `./configure --disable-udev --enable-static --disable-shared`.
  - `librtlsdr` without its CMake files, which insist on a shared library and fail against a static `libusb`. Compile
    `src/librtlsdr.c` and `src/tuner_{e4k,fc0012,fc0013,fc2580,r82xx}.c` with `-DDETACH_KERNEL_DRIVER=1` into
    `librtlsdr.a`, and `src/rtl_test.c` with `src/convenience/convenience.c` into `rtl_test`.
  - `rtl_433`: CMake with `-DENABLE_RTLSDR=OFF -DENABLE_SOAPYSDR=OFF -DENABLE_OPENSSL=OFF`.
  - `multimon-ng`: CMake with `-DX11_SUPPORT=OFF -DPULSE_AUDIO_SUPPORT=OFF -DSDL3_SCOPE=OFF`, or it links X11,
    PulseAudio and SDL3.

  In the container, CMake finds the cross compiler through the image's `CMAKE_TOOLCHAIN_FILE`.
- [ ] **Step 2:** Ignore `/radio/deps/`, `/radio/test`, `/radio/radio`, `/radio/radio-host`, `/radio/*.pak/`.
- [ ] **Step 3:** Run `make deps && deps/host/bin/rtl_433 -V && deps/host/bin/rtl_test -h`. Expected: a version and a
  usage text.
- [ ] **Step 4:** With Docker running: `make deps-brick && file deps/brick/bin/*`. Expected: three `ARM aarch64`,
  `dynamically linked` programs. `readelf -d` on them lists only `libc`, `libm`, `libpthread` and `librt`.
- [ ] **Step 5:** Commit: `build(radio): fetch and build the driver and the decoders`.

### Task 2: The dongle, V3 and V4

**Files:** Create `radio/dongle.h`, `radio/test.c`.

**Interfaces:** Produces

```c
#define TUNER_FROM 24000000u // a V3's tuner starts here
typedef struct {
    rtlsdr_dev_t *dev; // NULL when closed or reading a file
    FILE *file;        // a .cu8 in place of a dongle
    char name[64];     // "RTLSDRBlog Blog V4", for the log
    int v4, direct, gain, ppm; // gain in tenths of dB, -1 automatic
    uint32_t centre, rate;
} dongle;
int  dongle_open(dongle *d, const char *file);                  // 1 opened, 0 none there, -1 can't open it
int  dongle_tune(dongle *d, uint32_t centre, uint32_t rate);    // 1 worked
int  dongle_gain(dongle *d, int gain);                          // picks the nearest gain the tuner has
int  dongle_ppm(dongle *d, int ppm);
int  dongle_read(dongle *d, void (*got)(const uint8_t *iq, int n, void *ctx), void *ctx); // blocks until closed or lost
void dongle_stop(dongle *d);                                    // makes dongle_read return
void dongle_close(dongle *d);
```

- [ ] **Step 1: Write the failing test.** `test.c` defines the `rtlsdr_*` functions itself. They append their name and
  value to a string, `calls`, and report the USB names the test sets and the gains 0, 9, 402 and 496.

```c
static void v3_below_24(void) {
    plug("RTLSDRBlog", "Blog V3");
    assert(dongle_open(&d, NULL) == 1 && !d.v4);
    dongle_gain(&d, 400);
    dongle_tune(&d, 100540000, 960000);
    *calls = 0;
    assert(dongle_tune(&d, 7340000, 960000) && d.direct);
    assert(!strcmp(calls, "direct 2, rate 960000, centre 7340000, "));
    *calls = 0; // the frequency goes first on the way up: turning direct sampling off retunes to the last one set
    assert(dongle_tune(&d, 100540000, 960000) && !d.direct);
    assert(!strcmp(calls, "centre 100540000, direct 0, rate 960000, manual 1, gain 402, "));
}
static void v4_below_24(void) {
    const char *names[] = {"Blog V4", "Blog V4L"};
    for (int i = 0; i < 2; i++) {
        plug("RTLSDRBlog", names[i]);
        assert(dongle_open(&d, NULL) == 1 && d.v4);
        dongle_tune(&d, 7340000, 960000);
        assert(!d.direct && !strstr(calls, "direct"));
    }
}
```

  Also: `plug("Realtek", "RTL2838UHIDIR")` (older V3s report this) behaves as a V3. 23999999 is direct, 24000000 is
  not. Tuning again on the same side of 24 MHz calls only `centre`. A gain set while direct is used after it. No dongle gives 0, a failing open gives -1. A
  failing `direct 0` makes `dongle_tune` return 0.
- [ ] **Step 2:** Run `make test`. Expected: it does not compile, `dongle.h` is missing.
- [ ] **Step 3:** Implement `dongle.h`. A file is read at the speed of `rate` and starts over at its end; its rate and
  centre come from its name, as `rtl_433` reads them (`433.92M_250k_...`). Log `name` and every driver error.
- [ ] **Step 4:** Run `make test`. Expected: `radio ok`.
- [ ] **Step 5:** Commit: `feat(radio): open and tune the rtl-sdr blog v3 and v4`.

### Task 3: Spectrum and bursts

**Files:** Create `radio/dsp.h`. Modify `radio/test.c`.

**Interfaces:** Produces

```c
#define BINS 1024
typedef struct { float peak[BINS]; /* dB, lowest frequency first */ /* ... */ } spectrum;
void spectrum_add(spectrum *s, const uint8_t *iq, int n);        // n bytes
void spectrum_take(spectrum *s, float out[BINS], int hide_centre); // the peaks since the last call
typedef struct {
    double at;        // seconds since the first sample
    float ms, db;
    int32_t offset;   // Hz from centre
    int n;
    uint32_t us[64];  // on, off, on ... of its first 64 pulses and gaps
} burst;
typedef struct { float over; /* dB over the floor, 10 at start */ /* ... */ } finder;
void finder_start(finder *f, uint32_t rate);
int  finder_add(finder *f, const uint8_t *iq, int n, burst *out, int max);
```

- [ ] **Step 1: Write the failing tests.** A tone at +100 kHz of 960 kS/s peaks in bin 512 + 107 (±1). A 2 ms tone
  inside a 50 ms row still peaks at least 20 dB over the rest. A burst made of 24 on-off pulses at 1.000 s, 48 ms
  long and 80 kHz above centre, at 250 and 960 kS/s: one burst, `at` within 2 ms, `ms` within 3, `offset` within 1 kHz, and each of `us` within 40.
  Two bursts 60 ms apart count as one, 150 ms apart as two. Noise alone for 10 s: no burst. The same input in pieces of
  2, 1000 and 262144 bytes gives the same bursts.
- [ ] **Step 2:** Run `make test`. Expected: it does not compile.
- [ ] **Step 3:** Implement. Radix-2 FFT on `float complex` with a Hann window. The floor is a slow average of the 1 ms
  powers that are not part of a burst.
- [ ] **Step 4:** Run `make test`. Expected: `radio ok`.
- [ ] **Step 5:** Commit: `feat(radio): add the spectrum and the burst finder`.

### Task 4: The app with waterfall and tuning

**Files:** Create `radio/main.c`, `radio/launch.sh`. Modify `radio/dsp.h`, `radio/test.c`, `radio/Makefile`.

**Interfaces:** Consumes Tasks 2 and 3. Produces `int parse_mhz(const char *text, uint32_t *hz)` in `dsp.h`; in
`main.c` the signal thread, which later tasks add to, and `struct { int gain, squelch, over, rate433, ppm; } set`.
Usage: `radio FOLDER [FILE.cu8]`. `make host` builds `radio-host` for the laptop.

- [ ] **Step 1: Write the failing test.** `parse_mhz`: `"433.92"` is 433920000, `"7.1"` is 7100000, `"0.5"` is 500000,
  `"1766"` is 1766000000. `""`, `"."`, `"abc"`, `"1.2.3"`, `"-5"`, `"0.4"`, `"1767"` and `"9999"` return 0 and leave
  `*hz` alone.
- [ ] **Step 2:** Run `make test`, see it fail, implement, see it pass.
- [ ] **Step 3:** Threads. The dongle thread opens, reads and retries every second. Its callback copies into a ring of
  4 s at 960 kS/s and counts what doesn't fit. The signal thread takes from the ring. The main thread draws 20 waterfall
  rows per second. Tuning calls go to the driver from the signal thread only.
- [ ] **Step 4:** Receiver view, in `screen.h`'s 512x384 units: frequency at 16, 8 in a 64 px font; mode and step at the
  right; spectrum at 0, 52, 512x100; waterfall at 0, 156, 512x188 as a streaming texture; footer at 16, 352. The gray
  runs from the floor (`BACK`) to 40 dB above it (white). The steps are 10 Hz, 100 Hz, 1, 5, 10, 12.5, 25 and
  100 kHz, and 1 MHz.
- [ ] **Step 5:** D9 for the frequency, and Options with the values from the spec, saved to `settings.txt` as
  `name value` lines. An unknown line or a value out of range is ignored. With a V3 below 24 MHz the gain row reads
  `gain  not used below 24 MHz on this dongle`. The texts for a missing dongle and for one that won't open are the
  spec's.
- [ ] **Step 6:** `launch.sh` is `meshcore/launch.sh` with
  `PATH="$PWD:$PATH" ./radio /mnt/SDCARD/Radio > log.txt 2>&1` at its end.
- [ ] **Step 7:** Run `make host`, then `radio-host` with a made-up tone file. Expected: a line at the tone's place.
  With the V3 in the laptop: broadcast stations show as wide bands at 100 MHz, 7.1 MHz logs
  `Enabled direct sampling mode, input 2`, and 100 MHz works again after it. Pulling the dongle shows the text,
  plugging it in continues.
- [ ] **Step 8:** Commit: `feat(radio): add the receiver view with waterfall and tuning`.

### Task 5: The 433 view

**Files:** Create `radio/decode.h`. Modify `radio/main.c`, `radio/test.c`.

**Interfaces:** Consumes `burst`. Produces

```c
typedef struct { char key[24], val[72]; } field;
int json_fields(const char *line, field *out, int max); // lists and objects inside are kept as text; 0 if broken
typedef struct { pid_t pid; int in, out; /* ... */ } child;
int  child_start(child *c, char *const argv[]);
int  child_feed(child *c, const void *data, int n, unsigned now_ms); // never blocks; 0: restart it
int  child_line(child *c, char *line, int size);
void child_stop(child *c);
typedef struct { char name[48]; uint32_t hz; float db, ms; int count, known; double at; field f[24]; int nf; } row;
void rows_burst(const burst *b, uint32_t centre);
void rows_decode(const field *f, int n, double child_started);
void rows_tick(double now); // lists bursts as unknown after 1 s
```

- [ ] **Step 1: Write the failing tests.**
  - `json_fields` on this line, printed by the real program:
    `{"time" : "@1.000000s", "model" : "probe", "count" : 1, "rows" : [{"len" : 24, "data" : "b2f0aa"}], "freq" : 433.955}`
    gives five fields, `rows` as text. `\"`, `\\` and `\u00b0` are decoded. A line cut in half gives 0.
  - Burst at 1.000 s, decode `@1.000000s`: one known row with our frequency, not 433.955. The burst alone: no row at
    1.9 s, an unknown one at 2.1 s. A decode with no burst: a known row with the decoder's frequency.
  - A decode that comes after its burst was listed as unknown replaces that row's count, it doesn't add a second row.
  - Same model, id and channel: count 2, moved to the top. Unknown bursts 20 kHz and 10% apart join, 30 kHz or 30%
    apart don't.
  - `child_feed` to `sleep 9` returns 1 until its pipe has been full for 2 s, then 0. To a child that exited: 0, and no
    `SIGPIPE`.
- [ ] **Step 2:** Run `make test`, see it fail, implement `decode.h`, see it pass.
- [ ] **Step 3:** The view: header, waterfall at 0, 36, 512x120, seven rows 24 high from y 162 every 26, footer. A opens
  the details, X tunes the receiver to the row in AM, Y switches. A burst's details are its on and off times.
  `rtl_433` gets the arguments from the spec. The texts for an empty list and for a restarted decoder are the spec's.
- [ ] **Step 4:** Run `radio-host` with the made-up burst file from the spec's check, and with the V3 and a real remote.
  Expected: one row per device, unknown ones after a second.
- [ ] **Step 5:** Commit: `feat(radio): list decoded devices and unknown bursts at 433 mhz`.

### Task 6: Raw recording

**Files:** Create `radio/record.h`. Modify `radio/main.c`, `radio/test.c`.

**Interfaces:** Produces

```c
typedef struct { long long split, spare; /* 2 GB and 200 MB, smaller in tests */ const char *problem; /* ... */ } recorder;
int  record_start(recorder *r, const char *dir, uint32_t hz, uint32_t rate, int wav); // starts its thread
void record_add(recorder *r, const void *data, int n); // copies into a 4 s buffer, never blocks
void record_stop(recorder *r);                         // writes out the buffer and closes the file
```

- [ ] **Step 1: Write the failing tests**, in a temporary folder. The name is `433.92M_250k_20261231-104912.cu8` for
  433920000 Hz and 250000 S/s, and `100.300M_20261231-104912.wav` for sound. With `split` 1000, 3500 bytes make four
  files that joined equal the input. A file with that name already there: `-2` is added before the ending, the old file is
  unchanged. A new frequency starts a new file. A full buffer stops the recording and sets `problem`. With `spare` above
  the free space, `problem` is `Recording stopped, the card is full`. A `.wav` that was never stopped has a
  valid header for all but its last second.
- [ ] **Step 2:** Run `make test`, see it fail, implement `record.h`, see it pass.
- [ ] **Step 3:** Start and stop from Options, with time and size in the header. Losing the dongle stops the recording
  first.
- [ ] **Step 4:** Record from `radio-host` in the 433 view and run `deps/host/bin/rtl_433 -r` on the file. Expected: the
  same devices as on screen.
- [ ] **Step 5:** Commit: `feat(radio): record raw samples`.

### Task 7: Sound

**Files:** Modify `radio/dsp.h`, `radio/main.c`, `radio/test.c`.

**Interfaces:** Produces

```c
enum { WFM, NFM, AM, USB, LSB, PAGER };
typedef struct { int mode; float level; /* dB, for the squelch */ /* ... */ } demod;
void demod_start(demod *d, int mode, uint32_t rate, int32_t shift); // shift: Hz from the dongle's centre
int  demod_add(demod *d, const uint8_t *iq, int n, int16_t *out);   // 48000 per second, 22050 for PAGER
```

| Mode | Kept around the frequency | Then |
|---|---|---|
| WFM | ±100 kHz at 240 kS/s | FM, 50 µs de-emphasis, 15 kHz low-pass |
| NFM, PAGER | ±8 kHz | FM. PAGER: no de-emphasis, no squelch |
| AM | ±5 kHz | Size of the signal, average removed, automatic volume |
| USB, LSB | +300 to +2700 Hz, or the same below | Real part, automatic volume |

- [ ] **Step 1: Write the failing tests.** Every mode gives back a 1 kHz tone that is 20 dB over everything else, with
  the signal 240 kHz below centre at 960 kS/s. In USB, a tone 1 kHz below the frequency comes out at least 40 dB
  weaker than one above, and the reverse in LSB. A tone 10 Hz higher comes out 10 Hz higher. 960000 samples give
  48000, and 970200 give 22050, in pieces of any size.
- [ ] **Step 2:** Run `make test`, see it fail, implement, see it pass.
- [ ] **Step 3:** The sound thread: ALSA `default`, 48 kHz mono, 100 ms, blocks of 512. It repeats or drops one sample
  when the queue is more than 20 ms off. B mutes, X changes the mode, the squelch is off at start. Sound recording in
  Options uses `record_start(…, 1)`.
- [ ] **Step 4:** With the V3 in the laptop: a broadcast station plays for 5 minutes without a gap, and its `.wav` plays
  in `aplay`. Below 24 MHz, a broadcast station in AM, and sideband voices when there are any.
- [ ] **Step 5:** Commit: `feat(radio): add fm, am and sideband sound and its recording`.

### Task 8: Pagers

**Files:** Modify `radio/main.c`, `radio/decode.h`, `radio/test.c`.

- [ ] **Step 1: Write the failing test.** `pager_text(const field *f, int n, char *out, int size)` in `decode.h` gives
  `1234567  text` from `address` with `alpha`, `numeric` or `skyper`, and from `capcode` with `message`. A line
  without a text returns 0.
- [ ] **Step 2:** Run `make test`, see it fail, implement, see it pass.
- [ ] **Step 3:** In PAGER mode feed the sound to
  `multimon-ng -q --json -t raw -a POCSAG512 -a POCSAG1200 -a POCSAG2400 -a FLEX -` and show the newest seven
  messages in place of the waterfall. Messages are not saved.
- [ ] **Step 4:** Check the child with upstream's own samples:
  `ffmpeg -i deps/src/multimon-ng/test/samples/POCSAG_sample_-_1200_bps.flac -ar 22050 -ac 1 -f s16le -` into the same
  command. Expected: a line with `"address":273040` and an `alpha` text.
- [ ] **Step 5:** Commit: `feat(radio): show pager messages`.

### Task 9: On the Brick, with the V3

Needs the Brick on `adb`, the dongle in its second USB-C port, and Docker for the build. Steps 1 and 2 need only
Task 1, so they can be done as soon as the hardware is at hand.

**Files:** Modify `radio/Makefile`, `NOTES.md`, `README.md`. Create `radio/README.md`.

- [ ] **Step 1:** Push `deps/brick/bin/*` to `/mnt/SDCARD/Radio/check/` and run `rtl_test -s RATE` for 60 s at 250000,
  960000 and 2400000. Expected: `Found Rafael Micro R820T tuner` and no `lost at least` lines. Note the CPU use, and the battery
  level before and after.
- [ ] **Step 2:** Time `rtl_433 -r` on a one-minute raw file at both 433 rates. Expected: well under a minute. If 960 kS/s loses samples or is too slow, the receiver goes to 240 kS/s and
  the 433 view stays at 250.
- [ ] **Step 3:** `make pak`: `radio`, `rtl_433`, `multimon-ng`, `launch.sh`, `font.ttf`, the font's licence, and the
  licences of the four pinned programs with their commits and addresses. Push it and open Radio in Tools.
- [ ] **Step 4:** Repeat the hand checks of Tasks 4 to 8. Then: 10 minutes of raw recording at 960 kS/s without a stop,
  the dongle pulled out during a recording, no underruns in 5 minutes of sound, and Menu with Vol does not quit.
- [ ] **Step 5:** Write `radio/README.md` in the form of `meshcore/README.md`: buttons, files, the V3 and V4 table, how to
  build. Add rows to the main `README.md` and the measurements to `NOTES.md`.
- [ ] **Step 6:** Commit: `docs(radio): add the readme and the device measurements`.

### When a V4 turns up

Not a task, because we don't have one. `log.txt` should say `RTL-SDR Blog V4 Detected`. Then 7.1 MHz, 100 MHz and
433.92 MHz should each show signals, in that order and back. `Enabled direct sampling mode` must not appear. Until
then the README says "V4: built for it, not tried".
