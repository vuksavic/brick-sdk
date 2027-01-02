# brick-sdk

Build native apps for the TrimUI Brick, and type in them with the D-pad. This repository holds the
shared code for drawing and text entry, the build setup, a screen viewer for your computer, example
apps, and notes on how the device behaves.

Everything runs on a Brick (Allwinner A133P, aarch64, PowerVR GE8300, 1024x768) with
[NextUI](https://github.com/LoveRetro/NextUI), as a Tools pak from the SD card. The cross compiler
is NextUI's own toolchain image. Nothing here is made or endorsed by TrimUI or NextUI.

## Build your own app

You need Docker, `adb`, and a Brick running NextUI connected over USB. This makes a new app that you
can type in, from the smallest example:

```sh
mkdir myapp
sed 's/notepad/myapp/g; s/Notepad/MyApp/g; s/ notes.h//' notepad/Makefile > myapp/Makefile
sed 's#"screen.h"#"../d9/sdl/screen.h"#; s/screen_open("D9")/screen_open("MyApp")/' d9/sdl/main.c > myapp/main.c
sed 's#^\./d9 #./myapp #' d9/sdl/launch.sh > myapp/launch.sh && chmod +x myapp/launch.sh
make -C myapp pak && adb push myapp/MyApp.pak /mnt/SDCARD/Tools/tg5040/
```

Leave Tools and enter it again, and MyApp is in the list. Then edit `myapp/main.c`. It uses three files:

| File | What it gives you |
|---|---|
| `d9/sdl/d9.h` | The typing core: `d9_init`, then `d9_step(&s, buttons, milliseconds)` each frame, and the text is in `s.text`. Plain C, no SDL, so it also runs on other devices |
| `d9/sdl/screen.h` | The window, fonts and controller (`screen_open`, `read_buttons`), and drawing (`box`, `text`, `text_box`, `keypad`, or `keypad_keys` without its help line) |
| `d9/sdl/leds.h` | One flash of the LEDs for a message or a bell: `bell_step` each frame, `bell_end` on quitting |

`notepad/` is the next example to read, and `meshcore/` the largest.

Two rules keep the apps alike:

- **All typing goes through [D9](d9/)**, multi-tap or chorded: text, numbers, names, passwords. No app
  brings its own on-screen keyboard.
- **Gray only.** The colors are in `d9/sdl/screen.h`. What is selected is a lighter gray.

### Other devices

Only the Brick is tested. The TrimUI Smart Pro has the same chip and uses the same NextUI platform
(`tg5040`), but its screen is wider, so the layout would need work. For any other device, start with
the window size in `screen_open`, the scale in `box` and `text`, the controller line in `launch.sh`, and
the toolchain image in the `Makefile`.

## What works on the device

- **D9** (`d9/`): phone-keypad typing on the D-pad, as an SDL2 app and a PocketJS app.
- **Notepad** (`notepad/`), **MeshCore** (`meshcore/`) and **Terminal** (`terminal/`): three complete SDL2 apps that use it.
- **SDL2 hello-world** (`hello/`): cross-built C, logs SDL/display/input facts.
- **Screen mirroring** (`screen/`): Brick screen to the laptop over USB, hardware H.264, ~60 fps.
- **PocketJS port** (upstream PR
  [pocket-nexus/pocketjs#778](https://github.com/pocket-nexus/pocketjs/pull/778)): TypeScript UI
  apps on the Brick. GPU (GLES2) at ~60 fps / 13% of one core, gamepad input, PCM audio.
- **Pocket Applets** (pocket-nexus/applets with a small patch): Hacker News runs with live
  data. GitHub opens but stops at token sign-in.
- **MicroTS** (`pocket/build-microts.sh`): a TSX app compiled ahead of time to Rust, no JS engine
  on the device, 59 fps / 18% CPU.
- **PSPMAN** (`pspman/`): the closed-source PSP music player, run under NextUI's PPSSPP.

`NOTES.md` is the full log: device facts, measurements, decisions and dead ends.

## Layout

| Path | What |
|---|---|
| `hello/` | SDL2 hello-world + `Hello.pak` |
| `screen/` | `fbcast.c` (device encoder/server), `brick-screen.py` (laptop viewer) |
| `audiotest/` | SDL audio underrun probe, used to debug audio |
| `pocket/` | Scripts that build the PocketJS, applet and MicroTS paks from the checkouts below |
| `pspman/` | `PSPMAN.pak` launcher and a test FLAC |
| `d9/` | D9, phone-keypad typing on the D-pad: the method, its prior art, and the same screen in SDL2 and PocketJS |
| `notepad/` | Notepad: writes plain text notes with D9, SDL2 |
| `meshcore/` | MeshCore: messages through a LoRa companion radio on the USB port, SDL2 |
| `radio/` | Radio: a receiver, FM/AM/DAB+ tuner and 433 MHz monitor for an RTL-SDR dongle, SDL2. Not yet run on the Brick |
| `terminal/` | Terminal: a shell typed with D9, with tmux, btop, pfetch and ssh, SDL2 |
| `fonts/` | JetBrains Mono, under its own licence (SIL OFL 1.1) |
| `docs/` | Designs and plans, by date |
| `.tools/bun-1.4.2/` | The bun that PocketJS pins, from `pocket/setup.sh`, not tracked |

The PocketJS source lives outside this repository, in two sibling checkouts that `pocket/setup.sh`
gets at pinned versions:

| Path | Repository | What is added for the Brick |
|---|---|---|
| `../pocketjs` | fork `vuksavic/pocketjs` of `pocket-nexus/pocketjs`, branch `feat/trimui-brick` | The program at `programs/trimui-brick/`, build tool `tools/trimui-brick.ts` |
| `../pocket-applets` | `pocket-nexus/applets` | `pocket/applets-brick.patch`: the Brick in `tools/build.ts`, HN/GitHub full-screen at 512x384 |

Override the paths with `POCKETJS_DIR` and `POCKET_APPLETS_DIR`.

## Requirements

- Brick running NextUI, connected over USB. NextUI exposes a root adb shell with no setup.
- `adb`.
- C builds: Docker with image `ghcr.io/loveretro/tg5040-toolchain:latest` (gcc 8.3, TrimUI SDK
  sysroot). Start the daemon first: `sudo systemctl start docker`.
- PocketJS, MicroTS and applet builds: an x86-64 Linux computer with `git`, `curl`, `unzip`, `python3`,
  a C compiler, `pkg-config`, [rustup](https://rustup.rs), [uv](https://docs.astral.sh/uv/), and the
  SDL2, GLES and ALSA development packages (Debian and Ubuntu: `build-essential pkg-config libsdl2-dev
  libgles-dev libasound2-dev`). Then run `pocket/setup.sh` once. It gets the checkouts above, bun, the
  pinned Rust, and zig.
- Screen viewer: `python3`, `mpv`.

## Usage

Paks land in `/mnt/SDCARD/Tools/tg5040/` and show up under NextUI Tools. Each pak writes
`log.txt` into its own folder.

### SDL2 apps

```sh
cd hello && make pak && adb push Hello.pak /mnt/SDCARD/Tools/tg5040/
make host && ./hello-host 3          # desktop sanity check
make -C d9/sdl pak && adb push "d9/sdl/D9 SDL.pak" /mnt/SDCARD/Tools/tg5040/   # from the repository root
make -C notepad pak && adb push notepad/Notepad.pak /mnt/SDCARD/Tools/tg5040/   # Tools → Notepad
make -C terminal deps fonts deps-brick pak && adb push terminal/Terminal.pak /mnt/SDCARD/Tools/tg5040/   # Tools → Terminal
```

### Screen mirroring

```sh
cd screen && make                    # cross-build fbcast (once)
./brick-screen.py [fps=60] [kbps=8000]
```

Close mpv or press Ctrl-C to stop. View only; no input forwarding.

### PocketJS

```sh
pocket/setup.sh                      # once: gets the checkouts and tools
pocket/build.sh --deploy             # Tools → PocketJS (hello app; Menu quits)
pocket/build-applets.sh --deploy     # Tools → Hacker News, GitHub
pocket/build-microts.sh --deploy     # Tools → MicroTS Lab
d9/pocket/build.sh --deploy          # Tools → D9 PocketJS
```

The scripts call pocketjs's `tools/trimui-brick.ts`. The first build pulls the device's
`libSDL2`, `libGLESv2` and `libasound` over adb to link against, so connect the Brick for it.

Runtime switches without a rebuild: write them to `args.txt` in the pak, e.g.
`adb shell 'echo --cpu > /mnt/SDCARD/Tools/tg5040/PocketJS.pak/args.txt'`.
`--cpu` = software renderer on fbdev (~21 fps), `--vsync` = swap interval 1.

### PSPMAN

Install the PSPMAN EBOOT into NextUI's PPSSPP memory stick at
`Emus/tg5040/PSP.pak/PPSSPP/.config/ppsspp/PSP/GAME/PSPMAN/`, music into `.../PSP/MUSIC/`, then
`adb push pspman/PSPMAN.pak /mnt/SDCARD/Tools/tg5040/`.

## Internals

### Device

- NextUI treats the Brick as platform `tg5040` (same SoC as the Smart Pro), so the NextUI
  tg5040 toolchain targets it. Device glibc is 2.33; Rust builds target `.2.33` via zig.
- A pak is a folder with `launch.sh` + binary. NextUI runs `launch.sh` when picked in Tools.
- Display is fbdev only (`/dev/fb0`, BGRA, multiple pages). `/dev/dri` belongs to the GPU
  driver, there is no KMS and no `libgbm`. TrimUI's SDL 2.30.8 (`/usr/trimui/lib`) has a `mali`
  video backend that does EGL straight onto fb0, which gives a hardware GLES2 context.
- Gamepad `TRIMUI Player1` reports as an Xbox 360 pad. SDL's built-in mapping gets Select/Start
  wrong; `hello/launch.sh` overrides it with `SDL_GAMECONTROLLERCONFIG`. L2/R2 are digital axes.

### Screen mirroring

`brick-screen.py` pushes `fbcast` to `/tmp`, runs it, and sets up `adb forward tcp:5005`.
`fbcast` `pread`s the visible fb0 page (mmap of fb0 is uncached and 8x slower), feeds it to
the A133's Cedar hardware H.264 encoder, and sends length-prefixed frames. The viewer pipes
them into mpv and acks each frame. At most 4 frames are in flight; beyond that fbcast skips
captures. `adb forward` tops out at ~6 MiB/s, and before this limit queued frames played back
late in slow motion. Cost: 17% of one core, games keep 60 fps.

### PocketJS port

The program `programs/trimui-brick/` in pocketjs is one Rust binary, `pocket-trimui-brick`
(its README there has the details):

- **Host contract**: 512x384 logical at density 2, filling the 1024x768 panel. Apps, applets
  and MicroTS all build against it. `build.sh` exports it, compiles the app to a `.pkb`, and
  checks admission (bundle matches the exact host export) before the cross build.
- **Rendering** (`src/sdl.rs`): fullscreen SDL2 window + GLES 2.0 context, PocketJS's
  `pocket-gles2` renderer, flush = `SDL_GL_SwapWindow`. `--cpu` uses the generic CPU raster
  into fbdev instead. Linked against the Brick's own libs with RUNPATH `/usr/trimui/lib`.
- **Input**: evdev directly. `launch.sh` finds the pad by name in `/proc/bus/input/devices`.
  L2/R2 axes become ZL/ZR buttons. Menu quits on release, but not if Vol was pressed while
  Menu was held (NextUI uses Menu+Vol for brightness).
- **Audio** (`src/audio.rs`): implements PocketJS's `audio.pcm` capability (4 s16 streams,
  resampled to 44.1 kHz). A dedicated `SCHED_RR` thread writes to ALSA `default` with ~100 ms
  queued, keeping NextUI's software volume. SDL audio underran because TrimUI's SDL leaves its
  audio thread at normal priority. The device opens only when an app starts its first stream.
- **Network** (`src/net.rs`, applets only): the applet's worker does `io.http` through `ureq`
  + rustls with bundled roots (the Brick has no CA bundle). Requests go only to hosts in the
  pak's `hosts.txt`, taken from the applet's `pocket.app.json`.
- **Applets**: pocket-applets builds each applet's full-screen, buttons-only variant for device
  `trimui-brick`. `pocket/pocket-to-pkb.ts` extracts that variant from the `.pocket` package as
  a `.pkb`. X, YouTube and Discord are not built: they need Pocket Hub companion services
  (macOS only).
- **MicroTS** (`--features aot`, `src/aot.rs`): `pocket compile --aot` turns
  `apps/solid-aot-lab` into Rust, which is linked into the binary as the runtime's guest. No
  package, no QuickJS.

## Licence

MIT, see `LICENSE`. Two files keep other licences: the font in `fonts/` (SIL Open Font
License 1.1) and `pocket/applets-brick.patch` (GPL-3.0-or-later, like the applets it changes).
