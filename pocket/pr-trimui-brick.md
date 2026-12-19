Adds `programs/trimui-brick`: one PocketJS bundle on the TrimUI Brick (Allwinner A133P, PowerVR GE8300, 1024×768) as a NextUI Tools pak. **GPU rendering through TrimUI's SDL2 (GLES 2.0 on fb0), gamepad through evdev, `audio.pcm` through ALSA, a package worker's `net.http` over HTTPS, and MicroTS apps linked with `--features aot`.** Host contract `trimui-brick`: 512×384 points at raster density 2, the whole panel. The program README (`programs/trimui-brick/README.md`) describes each part.

## Changes outside the program

- `platforms/linux/evdev`: `Decoder::set_axis_buttons` / `Evdev::set_axis_buttons`. An absolute axis presses a button past the middle of its range. The Brick reports L2/R2 as ABS_Z/ABS_RZ (-32768 at rest, 32767 pressed); the program maps them to ZL/ZR. Test: `axis_buttons_press_past_the_middle_of_their_range`.
- `platforms/linux/alsa`: `Pcm::open_latency` chooses the buffer latency; `Pcm::underruns` counts recoveries. Test: `a_chosen_buffer_latency_opens_and_counts_no_underruns`.
- `apps/solid-aot-lab/trimui-brick.host.config.ts`: the lab's MicroTS config for this contract. It sits beside the app because an entry may not leave its config's folder.
- `tools/trimui-brick.ts`: `libs` (adb pull of the device's libSDL2, libGLESv2, libasound), `build` (cross build with cargo-zigbuild, glibc 2.33), `pak` (admission check, build, NextUI pak). Same shape as `tools/rg-ds-plus.ts`.
- Workspace: `programs/trimui-brick` joins `members`, not `default-members`. CI's default `cargo test` does not build it.
- `Cargo.lock`: `ureq` 2 with rustls and webpki-roots, plus `url`/`idna`/ICU dependencies. **The Brick has no CA bundle** (its curl 7.54.1 fails with `SSL certificate problem`), so the worker's HTTPS carries its own roots. The dependency is target-gated to Linux in `programs/trimui-brick/Cargo.toml` and no other crate uses it.

## Build

Needs `cargo-zigbuild`, zig and `adb` with the Brick connected (NextUI exposes a root adb shell over USB):

```sh
bun tools/trimui-brick.ts libs
bun tools/pocket.ts compile --config programs/trimui-brick/hello/pocket.host.config.ts --output "$PWD/.pocket-build/trimui-brick/hello.pkb"
bun tools/trimui-brick.ts pak --package .pocket-build/trimui-brick/hello.pkb --out .pocket-build/trimui-brick/PocketJS.pak
bun tools/trimui-brick.ts pak --aot apps/solid-aot-lab/trimui-brick.host.config.ts --out ".pocket-build/trimui-brick/MicroTS Lab.pak"
adb push .pocket-build/trimui-brick/PocketJS.pak /mnt/SDCARD/Tools/tg5040/
```

The pak appears under NextUI **Tools**; Menu quits back to NextUI.

## Device validation

Device: TrimUI Brick, NextUI `20260520-0 e9e9113`, kernel `4.9.191 #804` (TinaLinux), glibc 2.33, SDL 2.30.8 (`/usr/trimui/lib`). Frame rate = logged ticks over the run's wall time (startup included, 1 s clock resolution).

Build `b0091ac` (branch `feat/trimui-brick`, on `1b92280`), paks from `tools/trimui-brick.ts`, GPU default mode:

| Pak | Result |
|---|---|
| PocketJS (hello, a beep per button) | every button highlights and beeps; 57.6 frames/s (2074 ticks / 36 s); ALSA `100 ms buffer, 512-frame blocks`, **0 underruns** |
| Hacker News applet (worker HTTPS to `hacker-news.firebaseio.com`) | live top stories; 60.0 frames/s (1621 / 27 s) |
| MicroTS Lab (`apps/solid-aot-lab`, `--features aot`, no QuickJS) | value changes on button press; 58.6 frames/s (1348 / 23 s) |

All three exited 0 on Menu. Menu+Vol (NextUI's brightness chord) changes brightness and the app stays.

Earlier runs on this branch, before the last two commits (letterbox removal, MicroTS `alloc` fix, build tool), for the mode comparison and CPU cost (`/proc/<pid>/stat` utime+stime over 5 s):

| Run | Result |
|---|---|
| hello, GPU, swap interval 0 (default) | 57.6 frames/s (1440 / 25 s), **13% of one core** |
| hello, GPU, `--vsync` | 59.0 frames/s (2421 / 41 s), 13% |
| hello, `--cpu` (CPU raster on fbdev) | 20.6 frames/s (988 / 48 s), 99% |
| hello with beeps | 18% of one core |
| MicroTS Lab | 18% of one core |

GPU frames match the `--cpu` frame (PSNR 65–69 dB against the screen capture's H.264 noise).

Host checks on this branch: `cargo test --locked`; `cargo test -p pocket-gles -p pocket-gles2 -p pocket-linux-evdev -p pocket-linux-alsa`; `cargo test -p pocket-trimui-brick` with and without `--features aot`; `cargo clippy -p pocket-trimui-brick --all-targets --no-deps -- -D warnings`; `bunx tsc --noEmit`; `bun tools/test.ts --skip=AOT`.

## Limits

- The power button and auto-sleep are not handled inside the pak; quit with Menu before sleeping.
- Sound starts up to about 100 ms after the guest queues it (the ALSA buffer that removed the underruns).
- Tearing is not measured: the screen capture cannot show it.
- X, YouTube and Discord applets fetch Pocket Hub companion services and are not built for this device. The GitHub applet opens on its token sign-in screen. Applets need a matching `pocket-nexus/applets` change (full-screen layout at 512×384), sent separately.
- `tools/trimui-brick.ts libs` needs the device: the linker uses TrimUI's and PowerVR's binaries, which are not redistributed here.
