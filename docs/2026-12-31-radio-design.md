# Radio: an RTL-SDR receiver and 433 MHz monitor for the Brick

Status: approved 2026-12-31, with single sideband and recording added. Later the same day: works with the
RTL-SDR Blog V3 (the one we have) and V4. Device facts: `../NOTES.md`. Plan: `2026-12-31-radio-plan.md`.

## Intent

Plug an RTL-SDR dongle into the Brick and use it as a handheld radio tool. The 433 MHz view shows
which devices are sending nearby, including the ones it can't name. The receiver view tunes anywhere
the dongle reaches and plays what it hears.

The first idea was to port SDR++. That needs a new SDL2 backend and a reworked interface, because SDR++
expects a mouse and a large screen. The user chose to build our own.

## Goals

- One app, `Radio.pak`, with two views on the same dongle.
- 433 view: a live waterfall over a list of decoded devices and unknown bursts.
- Receiver view: spectrum, waterfall, and sound for broadcast FM, narrow FM, AM and single sideband.
- Pager text (POCSAG and FLEX) as another receiver mode.
- Recording of sound, and of the raw samples in both views.

## Non-goals

- Transmitting. The dongle can't.
- Other SDR hardware, or several channels at once.
- Watching 433 MHz while listening elsewhere. The dongle has one tuner.
- Playing raw recordings back in the app. `rtl_433 -r FILE` does that on a computer.
- Replaying signals, or decoding rolling-code remotes further than `rtl_433` does.

## Approaches

1. **One app, two views (picked by the user).** The app reads the dongle, draws, finds bursts and
   plays sound. `rtl_433` runs unmodified as a child process and gets the samples on stdin. One button
   goes from a burst to listening on its frequency.
2. Two apps sharing a header. Each is simpler, but going from a signal to listening means quitting one
   and opening the other.
3. `rtl_433` owns the dongle and the app shows its output. This is the quickest way to a device list, but
   it is weak on unknown bursts and does nothing for the receiver.

## Screens

The look is the one the other SDL apps have: `d9/sdl/screen.h` for the grays and the text, a header line,
rows on panels, and a footer with the buttons. The waterfall is the brightest thing on screen, and its
brightness only ever means signal strength. Nothing else moves by itself.

    433 MHz                                    433.920 MHz  250 kS/s
    [ waterfall, a mark at each burst                              ]
    Acurite-Tower 1234      21.4 °C  48%      -8 dB   x14   10:49:12
    unknown 433.88 MHz      38 ms            -15 dB    x3   10:49:07
    A: details  X: listen  Y: receiver  Start: options  Menu: quit

    100.300 MHz                       broadcast FM  step 100 kHz
    [ spectrum, the tuned channel marked                           ]
    [ waterfall                                                    ]
    A: type  B: mute  X: mode  Y: 433 MHz  Start: options  Menu: quit

- The 433 view has room for seven rows. The newest is on top, and the picked row stays picked when it
  moves down.
- Numbers sit in fixed columns, aligned right.
- The tuned frequency is the largest text in the receiver view, so it can be read at arm's length.
- The picked row uses white text only. The second gray is too faint on that background.

| Button | 433 view | Receiver view |
|---|---|---|
| Up, Down | Pick a row | Change the step, from 10 Hz to 1 MHz |
| Left, Right | | Tune by one step |
| A | Details: every field, or the burst's on and off times | Type a frequency with D9 |
| B | Back to the list | Mute |
| X | Listen on this row's frequency | Next mode |
| Y | Receiver view | 433 view |
| Start | Options | Options |
| Menu | Quit | Quit |

Options is a list in the same rows. A starts or stops a recording, Left and Right change a value: gain,
squelch, burst threshold, 433 sample rate, frequency correction in ppm. Values are kept in
`/mnt/SDCARD/Radio/settings.txt`. Many dongles are off by tens of ppm, and sideband voices sound wrong when they
are, so the correction can't be left out.

What the app says when something is missing or fails:

| State | Text |
|---|---|
| No dongle | Plug the dongle into the free USB port |
| It doesn't open | Can't open the dongle. Unplug it and plug it in again |
| 433 list still empty | Listening. Press a remote near the antenna to test |
| `rtl_433` was restarted | Decoder restarted, some signals were missed |
| Recording | recording 0:42, 81 MB (in the header) |
| Card nearly full | Recording stopped, the card is full |

## Design

- **Dongle.** `librtlsdr` over `libusb`, all in userspace. It goes in the second USB-C port, the always-on
  host that MeshCore uses. The app keeps retrying when there is no dongle or it is unplugged.
- **Threads.** The dongle callback only copies samples to a ring buffer. A signal thread reads it and does
  the FFT, the bursts, the demodulation and the pipes. Sound and recording each have a thread, and the main
  thread draws.
- **Waterfall.** 1024-point FFT over all samples, one column per pixel. Each row keeps the peak of its
  FFTs, so a burst of a few milliseconds still shows.
- **Centre spike.** RTL-SDR dongles show a false signal at the centre frequency. The receiver view tunes the
  dongle 240 kHz to the side and shifts back in software. The 433 view subtracts the average before drawing.
- **Bursts.** Power in 1 ms blocks against a slow noise-floor estimate. A burst starts 10 dB over the
  floor and ends after 100 ms of quiet, so the repeats of one button press count as one. Its frequency
  comes from the FFT peak.
- **Decoding.** `rtl_433 -r cu8:433.92M:250k:- -F json -M level -Y autolevel`. Without the last part it leaves out
  everything below -12 dB. Its times count from the first sample it
  was given, so a decode belongs to the burst that contains its time. A burst is listed as unknown after
  1 s with no decode, because `rtl_433` reads 0.52 s of samples at a time at 250 kS/s.
- **Rows.** Decodes group by model, id and channel. Unknown bursts group when they are within 25 kHz and
  20% of each other's length.
- **Listening from the list.** X tunes the receiver to the row in AM, where on-off signals can be heard.
  The 433 list stops growing meanwhile and is still there on return.
- **A decoder that falls behind.** Pipes never block the signal thread. If a pipe stays full for 2 s, or
  the child exits, the child is restarted with a new start time.
- **Sample rates.** 433 view: 250 kS/s, the `rtl_433` default, or 960 kS/s for more of the band. Receiver:
  960 kS/s, which divides evenly to 48 kHz sound. Pager mode: 970.2 kS/s, which divides evenly to the
  22050 Hz that `multimon-ng` wants.
- **Sideband.** Upper and lower are two modes. A band-pass filter keeps 300 to 2700 Hz on one side of the
  tuned frequency. The dongle is too coarse for 10 Hz steps, so the software shift does the fine tuning. AM and
  sideband get automatic volume.
- **Below 24 MHz.** Most sideband traffic is there, and the tuner chip doesn't reach it. The app handles both
  dongles by itself, see "V3 and V4".
- **Sound.** ALSA `default` from our own thread with 100 ms of buffer, because SDL audio had underruns on
  the Brick (see `NOTES.md`). The dongle and the sound chip have different clocks, so the thread drops or
  repeats a sample when the buffer drifts.

## Tuner

Added after the first version: a third view like a table radio, with a dial, a needle and three bands.

- FM and AM use the receiver's sound. Seeking reads the spectrum, which shows several channels at once, so the dongle
  moves only when all of those were looked at. A station is 10 dB over the noise and stronger than both neighbours.
- DAB+ is a child process, `radio-dab`, for the same reasons as `rtl_433`: raw samples in at 2.048 MS/s, records out with
  the stations' names, the text and the sound. It is our `dab.cpp` around the receiver of welle.io (`13563f4`), which brings
  its own FFT, AAC and MP2 decoders and has fast code for the Brick's processor. Its own program is not used, because it wants to
  own the dongle and the sound card.
- Changing the station starts the child again. That costs about a second of silence and needs no commands to it.
- On the Brick it decoded 11.7 s of a made-up block in about 2.6 s.

## V3 and V4

`librtlsdr` 2.0.3 (`797f814`) supports both. They share a USB id, so the driver and the app tell them apart by the
names the dongle reports: `RTLSDRBlog` and `Blog V4` (or `Blog V4L`, the Lite). Everything else is treated as a V3.

| | V3 | V4 |
|---|---|---|
| Tuner | R820T family | R828D |
| 24 MHz and up | Same for both | Same for both |
| Below | The app turns on direct sampling, input 2, when the dongle is tuned below 24 MHz | The driver adds 28.8 MHz and switches the input. Direct sampling stays off, it would bypass that |
| Gain below 24 MHz | None, the tuner is bypassed. Options says so | Works |
| False signals below 24 MHz | A strong station at F also shows at 28.8 MHz minus F | None from this |

Leaving direct sampling resets the tuner, so the app sets sample rate and gain again each time.

## Recording

Files go to `/mnt/SDCARD/Radio`, named so that `rtl_433 -r` reads frequency and rate from the name.

| What | File | Size per hour |
|---|---|---|
| Sound, 48 kHz mono | `100.300M_20261231-104912.wav` | 346 MB |
| Raw samples, 250 kS/s | `433.92M_250k_20261231-104912.cu8` | 1.8 GB |
| Raw samples, 960 kS/s | `433.92M_960k_20261231-104912.cu8` | 6.9 GB |

- The recording thread has a 4 s buffer, for the pauses SD cards take. If it overflows, the recording stops
  with a message, since a gap would put every later time off.
- A new file starts every 2 GB, because FAT32 stops at 4 GB, and whenever the frequency or rate of a raw
  recording changes.
- Recording stops when less than 200 MB is free.

## Decoders from SDR++

SDR++'s own readme lists three as working: the analog radio, M17 and Meteor.

| Decoder | Decision |
|---|---|
| Analog radio | We write our own. FM, AM and sideband are small, and theirs is tied to their signal library |
| Pagers | `multimon-ng` as a child process, like `rtl_433`. SDR++ lists its own as unfinished, and the FLEX part is an empty stub |
| M17 | Later, if wanted. It needs `codec2` and part of SDR++'s signal library |
| Meteor weather satellite | Left out. It saves raw symbols, and another program has to turn them into a picture |
| DAB | Left out, SDR++ lists it as unfinished. DAB+ comes from welle.io, see "Tuner" |
| VOR, analog TV, SSTV, HRPT, Falcon 9 | Left out. Listed as unfinished |

## Files

`radio/`, laid out like `meshcore/`: `dongle.h` (driver, V3 and V4, raw file as input), `dsp.h` (FFT, bursts, demodulation), `decode.h` (the child processes
and their JSON), `record.h`, `main.c` (threads, sound, screens), `test.c`, `Makefile`, `launch.sh`,
`README.md`. The four headers draw nothing. Screen and typing come from `d9/sdl/`. A script fetches and
builds `librtlsdr`, `rtl_433` and `multimon-ng` at pinned commits, untracked, in the toolchain container.

## Order

The dongle can't be connected to the Brick yet, so the app is built and tried on the laptop first. There it reads
the V3 if it is plugged in, or a raw recording in its place.

1. The driver and the two decoders, built for the laptop and the Brick.
2. The app with the waterfall and tuning.
3. The 433 view, and raw recording.
4. Sound: broadcast FM, narrow FM, AM, sideband, and sound recording.
5. Pagers.
6. The dongle check on the Brick, as soon as it can be connected. It needs only step 1.

## Checks

- `make test`, on the laptop: the FFT finds a tone. Made-up bursts are found with the right time, length
  and frequency, and a decode lands on its burst. FM, AM and both sidebands give back a known tone, and each
  sideband rejects the other. A recording splits at the limit without losing a sample.
- `make test` also runs the tuning code against a stand-in for the driver, as a V3 and as a V4, and checks the calls
  it makes on both sides of 24 MHz.
- Dongle check on the device: no lost samples in 60 s at 250, 960 and 2400 kS/s, `/dev/bus/usb` usable, CPU use
  of `rtl_433` at both 433 rates, and battery drain with the dongle in.
- Step 3 on the device: a known 433 MHz sensor or remote shows up, and a raw recording of it decodes on the
  laptop. The SD card keeps up with 960 kS/s for 10 minutes.

## Known and unknown

- Verified on the laptop, 2026-12-31: `rtl_433` (`c0db48e`) decoded two made-up bursts from a pipe at 250
  and 960 kS/s and gave their exact start times, 2.000 and 5.030 s. Its reported frequency was up to
  135 kHz off, which is why ours comes from the FFT.
- Also verified there: `rtl_433 -r` reads frequency and rate from a recording named as above.
- V4 support comes from reading the driver's source. We have no V4, so it stays unchecked until someone runs the
  app with one.
- Verified on the laptop: fed at live speed, `rtl_433` printed a decode within 0.1 s of the burst, with its
  input still open.
- Not checked: anything with a dongle on the Brick. If 960 kS/s loses samples or uses too much CPU, the
  receiver drops to 240 kS/s, which still fits broadcast FM.
- Two bursts at the same moment on different frequencies count as one.

## Licences

Our source stays MIT. `librtlsdr`, `rtl_433` and `multimon-ng` are GPL, so a published `Radio.pak` has to come
with their licences and source. Taking M17 from SDR++ would bring in GPL 3 code.
