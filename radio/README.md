# Radio

Listens with an RTL-SDR dongle on the TrimUI Brick. One view lists the devices that send around 433 MHz, one is a
receiver for FM, AM, single sideband and pagers, and one is a tuner for FM, AM and DAB+ stations. All can record.
Tools → Radio.

**The app has not been run on a Brick or with a dongle yet.** So far it was tested on a computer, with made-up signals,
recordings and a stand-in for the driver. On the Brick, the 433 MHz and DAB+ decoders were tried with recordings.

## Connecting the dongle

It is made for the RTL-SDR Blog V3 and V4. The dongle goes into the USB-C port that is not the charging port, which is always a
USB host and leaves the other one free for `adb`. Without a dongle the app says so and keeps looking.

| | V3 | V4 |
|---|---|---|
| 24 MHz and up | Yes | Yes |
| Below 24 MHz | Yes, without gain. A strong station at F also shows at 28.8 MHz minus F | Yes, with gain |

## Buttons

| Button | 433 MHz | Receiver | Options |
|---|---|---|---|
| Up, down | Pick a device | Tuning step, 10 Hz to 1 MHz | Pick an option |
| Left, right | | Tune | Change it |
| A | Its details | Type a frequency in MHz | Start or stop a recording |
| B | | Mute | Back |
| X | Listen on its frequency | Next mode | |
| Y | To the receiver | To the tuner | |
| Start | Options | Options | Back |
| Menu | Quit | Quit | Quit |

A frequency is typed with [D9](../d9/), the D-pad keypad.

### Tuner

| Button | FM and AM | DAB+ |
|---|---|---|
| Up, down | Seek the next station | Next station of the block |
| Left, right | Tune by one channel | Next block |
| L1, R1 | Through the stations you keep | Search for the next block with stations |
| A | Keep the station, or forget it | |
| B | Mute | Mute |
| X | Next band | Next band |
| Y | To 433 MHz | To 433 MHz |

## 433 MHz

`rtl_433` names the device and gives its values, such as a thermometer's temperature. What it does not know is listed as
unknown, with its frequency, width and length. Two bursts at the same moment on different frequencies count
as one. The list keeps 50 devices and is gone when the app closes.

At 250 kS/s the view covers 433.80 to 434.04 MHz. Options can widen it to 960 kS/s, for more CPU time.

## Receiver

The modes are broadcast FM (mono), narrow FM, AM, upper and lower sideband, and pagers. Pagers have no sound: their messages
(POCSAG and FLEX, through `multimon-ng`) are listed in place of the waterfall. Many countries forbid
reading messages meant for others.

The squelch is off at first. Its option shows how strong the current signal is, so you can set it a little below that.

## Tuner

FM is 87.5 to 108 MHz in steps of 100 kHz, in mono. AM is medium wave, 531 to 1602 kHz in steps of 9 kHz as in Europe, Africa and
Asia. For the 10 kHz steps of the Americas use the receiver. Each of the two keeps up to 12 stations.

DAB+ covers blocks 5A to 13F, and plays older DAB stations too. A block carries several stations and takes a second or two to show them.
Searching all 38 blocks takes over a minute when there is nothing.

## Files

Recordings go to `/mnt/SDCARD/Radio`, and `settings.txt` is there too.

| What | Name | Per hour |
|---|---|---|
| Sound | `100.300M_20261231-104912.wav` | 346 MB |
| Raw samples, 250 kS/s | `433.92M_250k_20261231-104912.cu8` | 1.8 GB |
| Raw samples, 960 kS/s | `100.54M_960k_20261231-104912.cu8` | 6.9 GB |
| Raw samples, DAB+ | `227.36M_2048k_20261231-104912.cu8` | 14.7 GB |

`rtl_433 -r FILE` reads a raw recording. A new file starts every 2 GB, and when a raw recording changes frequency or rate.
Recording stops when less than 200 MB is free.

## Build

```sh
make deps        # the driver and the decoders for this computer; needs cmake
make test        # tuning, signals, sound, decoding and recording, without a dongle
make host        # the app for this computer
make deps-brick  # the driver and the decoders for the Brick; needs Docker
make pak         # Radio.pak; needs Docker
```

`PATH="$PWD/deps/host/bin:$PATH" ./radio-host FOLDER FILE.cu8` plays a raw recording instead of a dongle.

`dongle.h` talks to the dongle, `dsp.h` turns samples into spectrum, bursts and sound, `decode.h` runs the decoders,
`tuner.h` has the bands and how to seek, `record.h` writes the files. None of them draws, that is `main.c`. `dab.cpp` is a
program of its own around the receiver of [welle.io](https://github.com/AlbrechtL/welle.io).

## Licences

The app's own source is MIT, like the rest of this repository. `librtlsdr`, `rtl_433`, `multimon-ng` and `welle.io` are GPL and `libusb` is LGPL. The
app contains `librtlsdr`, so a pak you give to others has to follow the GPL. `licences/` in the pak has the licences and
the exact versions, but you also have to offer the source.
