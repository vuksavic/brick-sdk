# TrimUI Brick: development notes

Running log of what we know and what we've done. Mark facts as verified (V) once
confirmed on the device or in source; unmarked = from web research, not yet checked.

## Device

- TrimUI Brick, official codename TG3040 (TrimUI GitHub repos `firmware_brick`, `assets_brick`).
  Smart Pro is TG5040; same SoC.
- SoC: Allwinner A133P, 4x Cortex-A53 @ 1.8 GHz, aarch64.
- GPU: Imagination PowerVR GE8300 @ 660 MHz, closed `pvrsrvkm` driver.
- Kernel: Allwinner BSP (vendor), not mainline.

### On-device facts (V, via adb, 2026-11-21)

- `Linux TinaLinux 4.9.191 #804 SMP PREEMPT Sun Dec 15 07:43:14 UTC 2024 aarch64`.
- RAM 998332 kB (1 GB). glibc 2.33 (`/lib/libc-2.33.so`), newer than the SDK's 2.28, fine.
- SDL2 2.30.8 at `/usr/trimui/lib/libSDL2-2.0.so.0` (SDK headers are 2.26.1; ABI-compatible).
- NextUI `NextUI-20260520-0 e9e9113`. Its processes run with
  `LD_LIBRARY_PATH=/mnt/SDCARD/.system/tg5040/lib:/usr/trimui/lib`; paks inherit it.
- Display: `fb0` mode `U:1024x768p-60`, 32 bpp, virtual size 1024x16384 (many pages).
- Input (`/sys/class/input`): event0 `sunxi-keyboard`, event1 `axp2202-pek` (power key),
  event2 `audiocodec sunxi Audio Jack`, event3 `TRIMUI Player1` (gamepad).
- SD card: `/dev/mmcblk1p1` at `/mnt/SDCARD` (here 116 GB, FAT32/exFAT).
- `wpa_supplicant` on `wlan0` running; no sshd/dropbear running.

### Graphics + input under SDL2 (V, hello run 1, log in `hello/logs/run1.txt`)

- `SDL_GetCurrentVideoDriver()` = `mali`; `SDL_CreateRenderer` gives `opengles2`
  (hardware accelerated). Display 0 = 1024x768 @ 60 Hz. Fullscreen window works.
- TrimUI's SDL build prints debug noise to stdout (`current_mode`, `SDL_UDEV_DEVICEADDED ...`,
  `MALI_CreateWindow:... done.`). Harmless.
- Gamepad (`TRIMUI Player1`, `/dev/input/event3` + `/dev/input/js0`) shows in SDL as
  `"Xbox 360 Controller"`: 15 buttons, 6 axes, 1 hat. No SDL keyboard events seen.
- D-pad = hat 0, standard SDL bits: 1 up, 2 right, 4 down, 8 left (diagonals OR'd: 3, 6, 9, 12).
- L2 = axis 2, R2 = axis 5, digital: -32768 at rest, 32767 pressed.
- **Decision (2026-11-21): treat the pad as an Xbox 360 controller and use SDL's
  GameController API with SDL's documented (Xbox-positional) names.** Don't use raw indices.
  - Pad identifies as a real X360 pad: GUID `0300a3845e0400008e02000014010000`
    (vendor 045e Microsoft, product 028e). SDL 2.30.8 applies its built-in
    `X360 Controller` mapping automatically (V).
  - Built-in mapping is wrong for Select/Start on the Brick (expects back:b6, start:b7,
    leftstick:b9, rightstick:b10; Brick sends Select=b9, Start=b10). Fix = SDL's documented
    `SDL_GAMECONTROLLERCONFIG` override with the same GUID, set in each pak's `launch.sh`
    (see `hello/launch.sh`). Verified on device: SDL loads it (`crc:84a3`).
  - Resulting SDL names: `a` = bottom (printed B), `b` = right (printed A), `x` = left,
    `y` = top, `back` = Select, `start` = Start, `guide` = Menu, shoulders L1/R1,
    triggers L2/R2 (digital), D-pad = dpup/dpdown/dpleft/dpright. Vol-/Vol+ (b13/b14) are
    not in the mapping; read them as raw joystick buttons if needed.
- Raw button indices. Select/Start/Menu/Vol (V) from run 2 (`hello/logs/run2.txt`, pressed in a
  known order) and run 1. Face buttons + L1/R1 indices seen on device; which letter is
  which comes from NextUI `workspace/tg5040/platform/platform.h`:

  | Button | SDL joy index | Notes |
  |---|---|---|
  | B | 0 | bottom face button (Xbox "A" position), per NextUI |
  | A | 1 | right, per NextUI |
  | Y | 2 | left, per NextUI |
  | X | 3 | top, per NextUI |
  | L1 / R1 | 4 / 5 | (V) |
  | L2 / R2 | axis 2 / axis 5 | (V) digital, -32768 rest / 32767 pressed |
  | D-pad | hat 0 | (V) 1 up, 2 right, 4 down, 8 left |
  | **Select** | **9** | (V) NextUI's table says 6 (and calls 9 "L3"): wrong for the Brick under SDL |
  | **Start** | **10** | (V) NextUI's table says 7 (and calls 10 "R3") |
  | Menu | 8 | (V) |
  | Vol- / Vol+ | 13 / 14 | (V) |
  | Power | evdev code 102/116 | `axp2202-pek`, not a joystick button |

  Indices 6, 7, 11, 12 never fired in either run. The face-button letter mapping
  (0=B, 1=A, 2=Y, 3=X) is not yet confirmed with a known press order.

### Shell access (V)

- Plugging the Brick into USB under NextUI gives a root ADB shell, no setup needed:
  `/bin/adbd -D` runs from the stock rootfs. USB ID `18d1:d002` (generic Google ADB ID,
  garbled product strings). `adb shell`, `adb push`, `adb pull` all work.
- Deploy loop: `make pak && adb push Hello.pak /mnt/SDCARD/Tools/tg5040/`.
- The Brick's adbd is old: `adb exec-out` fails ("error: closed"), `adb shell -T` fails
  ("device only supports allocating a pty"). The pty mangles binary output (`\n` becomes
  `\r\n`) and there's no `stty` to switch it to raw. For binary data use `adb pull`/`push`
  or `adb forward` + a TCP socket. Raw throughput through adb is ~5 MB/s.
- Device has busybox v1.27.2 (`nc`, `gzip`, `dd`), no `stty`/`lz4`/`zstd`. zlib 1.2.8 in `/usr/lib`.

### Screen mirroring in `screen/` (V, 2026-11-21)

- **Current (v5, hardware H.264):** `screen/brick-screen.py [fps=60] [kbps=8000]` = view-only
  scrcpy equivalent. Pushes `fbcast` to `/tmp`, `adb forward tcp:5005`, retries until fbcast
  answers, passes length-prefixed H.264 frames into mpv (`--demuxer-lavf-format=h264 --untimed
  --profile=low-latency`), acks each frame. fbcast's per-second stats print in the terminal.
- `screen/fbcast.c` (device side): one Cedar VE H.264 encoder for the process lifetime
  (Main@4.1, CABAC, QP 10-45, keyframe every second, input `VENC_PIXEL_ARGB`). Each frame:
  `pread` the visible page (follows yoffset) straight into the encoder's input buffer,
  flush cache, encode, send. New viewer = SPS/PPS + forced keyframe. Ack-based flow control,
  max 4 frames in flight. Binds 127.0.0.1 only. Protocol documented at the top of the file.
- Cedar encoder API facts (V): sequence is `MemAdapterGetOpsS` + `CdcMemOpen`,
  `VideoEncCreate(VENC_CODEC_H264)`, `VideoEncSetParameter(VENC_IndexParamH264Param)`,
  `VideoEncInit`, `VideoEncGetParameter(VENC_IndexParamH264SPSPPS)`, `AllocInputBuffer`
  (nSizeY = w*h*4, nSizeC = 0 for RGB); per frame `GetOneAllocInputBuffer` → fill
  `pAddrVirY` → `FlushCacheAllocInputBuffer` → `AddOneInputBuffer` → `VideoEncodeOneFrame` →
  `AlreadyUsedInputBuffer` → `ReturnOneAllocInputBuffer` → `GetOneBitstreamFrame` (pData0/1) →
  `FreeOneBitStreamFrame`. Link `-lvencoder -lMemAdapter -lVE -lcdc_base`, include
  `$SYSROOT/usr/include/allwinner/include`. `ic_version = 0x3021000012010`.
  Byte order: fb bytes B,G,R,X = `VENC_PIXEL_ARGB`; `VENC_PIXEL_BGRA` swaps red/blue.
  Teardown logs `CdcIonFree ... errno:22` (so the encoder is kept alive, not recreated per viewer).
  `/dev/cedar_dev` and `/dev/g2d` are root-only (fine under adb).
- fb0 pixel layout: `B@0 G@8 R@16 A@24` (BGRA in memory).
- Performance findings (GBA game via gpsp running, cap 60):
  - v1 (mmap+memcpy, single-thread deflate, sleep after work): ~10 fps. Copy 50 ms, deflate 32 ms.
  - **Userspace mmap of fb0 is uncached**: memcpy of a 3 MB frame 40 ms (1 thread),
    23 ms (2), 17 ms (4), 20 ms (every other row). `pread()` on /dev/fb0: 4.9 ms, full and
    fresh (verified). Measured 14 ms inside fbcast with the game running.
  - v2 (pread, BGR, 8 parallel bands, deadline pacing): ~30 fps sent and assembled,
    ~90 kB/frame. Per frame: read 14 ms, pack+deflate 18 ms, write 0.6 ms.
  - NextUI menu: 55 kB/frame. Game list with box art + scrolling title: 456 kB/frame.
  - USB is not the bottleneck at these rates.
  - v3 (double-buffered: read frame k+1 while bands compress k; default cap 60): ~58 captures/s
    at cap 60. Band work fully hidden behind the 13-15 ms read (wait 0.3-0.8 ms). Sent fps follows
    what changes on screen (scene with 2-3 changed bands/frame: 18-45 fps sent).
    Full-motion estimate: max(read 15, deflate 18) ms, so ~53 fps.
  - Cost on the Brick: fbcast uses ~180% of one core (of 400%) at cap 60. Biggest piece is
    the kernel copy in `pread` (~15 ms per capture). Use `brick-screen.py 30` while gaming if
    the emulator stutters.
  - Laptop receiver (Python): 6% of one core at 35 fps. Not a bottleneck; inflate and memcpy
    run in C (zlib-ng). Rewriting it in Rust would not change the frame rate.
  - Bug in v3: a 3 s in-game walk showed up late and took ~7 s in mpv.
    - Not the device: game presents 60.4 flips/s alone, 58.6 with fbcast at cap 60
      (`flips` counter = yoffset changes polled every 1 ms).
    - Not mpv: takes 63 fps of 1024x768 bgr24 into a window (vsync), 720 fps with `--vo=null`.
    - **`adb forward` tops out at 6.0 MiB/s** (32 MiB incompressible in 5.3 s). Busy scenes
      exceed it; the excess frames queued in socket/adb buffers (MBs) and played back late
      in slow motion instead of being dropped.
  - v4 fix: ack-based flow control. Viewer sends 1 byte per frame shown; fbcast keeps at most
    2 frames unacked and otherwise skips the capture (no deflate, so band zlib streams stay
    in step). Verified with a 10 fps viewer: fbcast sends ~10 fps, skips ~47/s, no backlog.
    Latency is bounded to ~2 frames; frame rate degrades instead of time stretching.
  - Where the 6 MiB/s limit comes from (V): the USB link is USB 2.0 High Speed, 480 Mbit/s
    (~35-40 MB/s usable), so it's software. `adb features` returns nothing: the Brick's adbd
    is a legacy one (no shell_v2/exec-out, small packets acked one by one).
  - USB gadget: configfs gadget `g1` with only `ffs.adb`; kernel has `CONFIG_USB_F_FS` /
    `CONFIG_USB_CONFIGFS_F_FS` but no ECM/RNDIS/NCM (no USB ethernet). FunctionFS would allow
    a custom userspace USB bulk function, or a newer adbd on the same `ffs.adb`.
  - **Hardware video encoder present**: `/dev/cedar_dev`, `/dev/g2d`, `/dev/ion`; device libs
    `libvencoder.so`, `libvenc_h264.so`, `libvenc_h265.so`, `libvenc_jpeg.so`, `libVE.so`,
    `libOmxVenc.so` (built from TrimUI's `brick_tina_1.1.0` / `a133-aw3` Tina tree, symbols
    `VideoEncCreate`). SDK has headers: `$SYSROOT/usr/include/allwinner/include/vencoder.h`,
    `$SYSROOT/usr/include/ion_mem_alloc.h`, and the libs to link against.
  - v5 (hardware H.264, measured with the GBA game running): ~59 fps sent, 0 skipped,
    ~16 kB/frame (8 Mbps target), per frame read 6-10 ms + encode 4.7 ms. fbcast 17% of one
    core (v4: 180%). Game keeps 60.3 flips/s (unaffected). Python receiver ~0% CPU.
    Reconnect verified: second session decodes from its first byte.
  - With 2 frames in flight it capped at ~30 fps (ack round trip through adbd ~60 ms);
    4 in flight fixed it. Worst-case added latency ~4 frames (~66 ms).
- Not mirrored: anything the display engine composites outside fb0 (none seen so far).
  No input forwarding (scrcpy's control half); possible later via `/dev/uinput`.

## Firmware / CFW status

- TrimUI has not published u-boot or kernel source for the Brick. They published some
  libraries and an SDK, but no BSP (source: knulli.org Brick page).
- Knulli ships the stock bootloader, u-boot and kernel as binaries extracted from stock
  firmware. So the realistic CFW model is: stock kernel + our own userspace on SD.
- Community CFWs: NextUI (MinUI-based, now PolyForm Noncommercial 1.0.0 since 2026-08-15),
  MinUI, Knulli, StockMix, CrossMix, GammaOS Nano/Next. Boot mechanism of NextUI/MinUI not
  confirmed (whether they touch the kernel at all).
- Fully open CFW would need: mainline A133 support (partial upstream), an open GE8300 driver
  (none known working), and a Brick device tree from scratch. Research-grade effort.
- Kernel is GPL and shipped without source: a GPL source request to TrimUI is a legitimate
  option if we ever want to rebuild the kernel.
- Knulli has an A133 firmware-extraction guide, but it covers the Smart Pro only.

## Toolchain

- Official: https://github.com/trimui/toolchain_sdk_smartpro ("SDK and toolchain for TRIMUI
  Smart Pro TG5040", "Developerpackage - 20240105"). No Brick-specific toolchain repo found.
  Same SoC, so it should target the Brick too. gcc / sysroot / SDL2 versions not yet checked.
- In use (V): prebuilt NextUI image `ghcr.io/loveretro/tg5040-toolchain:latest`
  (source: github.com/LoveRetro/tg5040-toolchain; tags latest/main/modernize/pr-5).
  No local image build needed. Host Docker service is disabled by default:
  `sudo systemctl start docker` before building.
- Image contents (V, checked 2026-11-21):
  - gcc 8.3.0, triple `aarch64-nextui-linux-gnu`, at `/opt/aarch64-nextui-linux-gnu`.
  - Sysroot = TrimUI `SDK_usr_tg5040_a133p.tgz` (toolchain_sdk_smartpro release 20231018),
    at `$SYSROOT=/opt/aarch64-nextui-linux-gnu/aarch64-nextui-linux-gnu/libc`.
  - glibc 2.28. SDL2 2.26.1 (+ SDL2_image, SDL2_mixer, SDL2_ttf). pkg-config has egl,
    glesv2, alsa, libinput, libevdev, libudev, freetype2, openssl, sqlite3, lua, gstreamer,
    minigui, and a full Qt5 incl. Qt5Quick and Qt5WebEngine.
  - SDL2 video drivers compiled in: `mali`, `offscreen`, `dummy` (no KMSDRM, no X11/Wayland).
    `mali` is the fbdev+EGL backend; odd name for a PowerVR GPU, TrimUI patched SDL.
  - Env sets CC/CXX/CROSS_COMPILE/SYSROOT/PKG_CONFIG_*, `CMAKE_TOOLCHAIN_FILE`,
    `UNION_PLATFORM=tg5040`. Extra libs built in: libzip, bluez, libsamplerate, lz4.
- The toolchain is tg5040 (Smart Pro). Expected to run on the Brick (same SoC/userspace),
  not yet confirmed on device.

## Running our own code

- Stock firmware: believed to be `Apps/<name>/` on SD with `launch.sh` + `config.json`.
  Unverified, from memory only.
- NextUI (V, from repo `skeleton/`): this Brick runs NextUI. Platform dirs are
  `desktop h700 tg5040 tg5050`; no tg3040, so the Brick is tg5040 in NextUI.
  A tool pak = folder `<SD>/Tools/tg5040/<Name>.pak/` containing `launch.sh` + binary,
  shown in the Tools menu. Emulator paks go in `<SD>/Emus/tg5040/`. Built-in Battery.pak
  launch.sh is just `cd $(dirname "$0"); ./battery.elf`.
- Knulli: SSH via System Settings > Services > SSH; `ssh root@knulli`, password `linux`.
- ADB works under NextUI (see Shell access). Still unknown: UART pad locations.

## PocketJS

- https://github.com/pocket-nexus/pocketjs, MIT (Pocket3D parts under a separate license
  requiring a title card). ~1.9k stars, actively developed.
- TypeScript components (Solid / Vue Vapor / Octane) run in QuickJS; a `no_std` Rust core
  (pocketjs-core, taffy layout) builds a DrawList; each platform backend draws it.
- Targets: PSP, Vita, iOS, macOS, Symbian, PocketBook, ESP-IDF, SiFli, browser.
  No generic Linux / SDL2 / fbdev / DRM backend.
- Port to Brick would need: a Linux `platforms/` entry (SDL2 or EGL window, input via SDL or
  evdev), a `hosts/<id>/pocket.host.json` contract, and display/renderer/input/package-source
  driver traits. A GLES2 device already exists (`devices/gles/`, used by Symbian).
- Repo docs to read before porting: `docs/BACKENDS.md`, `docs/PLATFORM.md`,
  `docs/DEVICE_BUILDS.md`, and the "Native contract" page.
- Useful for app/launcher UI only. Does nothing for kernel/boot.

### Port recon (2026-11-21, clone at `pocketjs/`, commit 21ac1ca)

- Correction to the above: Linux support exists now.
  - `platforms/linux/`: Rust crates `drm` (KMS dumb buffers), `fbdev` (ARGB8888 staging,
    converts to 16/24/32 bpp, no vsync), `evdev` (buttons, hat, touch; no analog sticks),
    `alsa`, `hooks`, `worker`.
  - `programs/linux-kms/`: generic program. CPU renderer, tries DRM then falls back to
    fbdev, evdev input, `.pkb` from `--package`. Host contract compiled into the binary
    (`POCKETJS_PROFILE_RS`), example is 800x600. Has `--check` and `--headless`.
  - `programs/rg-ds-plus/`: Anbernic RG DS Plus, aarch64 Linux handheld, 2x 1024x768
    panels at 512x384 logical @ density 2. GPU path: libmali GBM + EGL + KMS page flips
    (`src/gpu.rs`, 707 lines) rendering with `devices/gles/pocket-gles2`. Own evdev key
    table in `src/main.rs`. Cross-built with `cargo-zigbuild` (`tools/rg-ds-plus.ts`).
- Brick GPU/display facts relevant to porting (V, adb):
  - `/dev/dri/card0` + `renderD128` belong to `pvrsrvkm` (the GPU), not a display
    controller. So no KMS output: the display is fbdev only (`/dev/fb0`).
  - PowerVR userspace in `/usr/lib`: `libEGL.so`, `libGLESv2.so`, `libGLES_CM.so`,
    `libIMGegl.so`, `libsrv_um.so`, `libpvrNULL_WSEGL.so` (null window system = EGL draws
    straight to the display). No `libgbm`. SDL's `mali` backend uses this EGL path.
  - Consequence: `linux-kms` should run unchanged on the Brick via its fbdev fallback
    (CPU rendering). The rg-ds-plus GPU path needs its GBM/KMS half replaced by plain
    EGL-on-fbdev. `pocket-gles2` itself (175 + 959 lines in `pocket-gles`) is reusable.
- Local toolchain: bun present. rustup auto-installed the repo's pinned Rust 1.98.1
  (side effect of running `rustup` inside the repo). No aarch64 Rust target, no zig or
  cargo-zigbuild yet. The Docker image's gcc 8.3 + glibc 2.28 sysroot could act as linker.

### Cross toolchain (V, 2026-11-21, plan Task 1)

- Rust 1.98.1 (repo pin) + `rustup target add aarch64-unknown-linux-gnu`.
- `uv tool install cargo-zigbuild --with ziglang` → cargo-zigbuild 0.24.1, zig 0.17.1. zig is not
  on PATH by itself: `export PATH="$(dirname $(find "$(uv tool dir)/cargo-zigbuild" -name zig -type f -perm -u+x | head -1)):$HOME/.local/bin:$PATH"`.
- **bun must be 1.4.2** (repo `.bun-version`). The global bun 1.3.9 fails `pocket host export`
  with `ResolveMessage: NameTooLong while resolving package 'data:text/javascript;base64,...'`.
  Project-local copy: `.tools/bun-1.4.2/bun-linux-x64/bun`
  (official oven-sh release zip, sha256 `36368fae…a913` matches SHASUMS256.txt). Global bun untouched.
  `bun install` (1.3.9) was fine: 263 packages.
- Proven: unmodified linux-kms cross-builds in 40 s with
  `cargo zigbuild --release -p pocket-linux-kms --target aarch64-unknown-linux-gnu.2.33`
  and runs on the Brick (`--help`, exit 0).

### PocketJS running on the Brick (V, 2026-11-21, step 1 = CPU/fbdev)

- Code: branch `trimui-brick` in `pocketjs/`. `programs/trimui-brick/` (program, host contract
  `trimui-brick`: 1024x768 panel, 512x384 logical @ density 2, buttons, baked glyphs) and
  `programs/trimui-brick/hello/` (test app: highlights held buttons).
- Build + deploy: `pocket/build.sh [--deploy]` (export → host admission check → compile →
  cross build → `pocket/PocketJS.pak`, pushed to `/mnt/SDCARD/Tools/tg5040/`). Launch from
  NextUI Tools → PocketJS. `pocket/launch.sh` finds the gamepad by name and logs to
  `PocketJS.pak/log.txt`.
- Verified on device: app visible (draws on NextUI's visible page, yoffset 768), every button
  highlights its label and clears on release, Menu quits to NextUI with exit 0, missing
  bundle exits 1 with `pocket-trimui-brick: No such file or directory (os error 2)`.
- Button mapping confirmed by pressing each one (PSP-style, intended): A = CIRCLE (confirm),
  B = CROSS, X = TRIANGLE, Y = SQUARE, L1/R1 = LTRIGGER/RTRIGGER, Select/Start.
- **Performance (CPU raster, fbdev): ~21 frames/s** (1410 frames in 67 s incl. startup),
  100% of one core, single thread, 9 MB RSS. Not yet a proven CPU ceiling: the program
  never calls `Framebuffer::set_partial_refresh(true)`, so every tick re-rasterizes and repacks
  the full 1024x768 frame even when nothing changes (runtime only tracks damage when the
  display descriptor has `partial_refresh`, `engine/runtime/src/coordinator.rs:796-798`), and
  the CPU frequency wasn't logged. Re-measure with partial refresh + `scaling_cur_freq` before
  deciding the GPU step is needed for 60 Hz.
- Menu quits on release, and not when Vol-/Vol+ went down while Menu was held: NextUI's
  background `keymon` uses Menu+Vol for brightness (found in final review). Vol keys 114/115
  arrive on the pad's evdev node (event3).
- Startup: first frame within ~1 s (busybox `date` has 1 s resolution; not measured finer).
  Tearing: none visible in captures (the fbcast capture can't show tearing reliably).
- Gotchas found: PocketJS `View` defaults to a row (like CSS flexbox): a full-screen column
  needs `flex-col`. `pocket compile --output` resolves relative paths against the app's
  folder, so pass absolute paths. Headless `--frames 3` passes even with a broken layout:
  the fbcast capture is the visual check.
- Open: the power button / auto-sleep are probably inert inside a pak (NextUI's sleep lives
  inside its own apps). Not tested yet. Quit with Menu before sleeping.

### GPU step recon (2026-11-21): PocketJS GLES2 on SDL2

- PocketJS GPU path = `devices/gles/pocket-gles2` (`pocket_gles2::Renderer<C: ContextAccess>`).
  GL calls are plain `extern "C"` symbols (`devices/gles/pocket-gles/src/raw.rs`), so the program
  links the GL library itself. A program supplies a `ContextAccess` (`ensure_current`,
  `bind_target`), registers a `TargetConfig` (window size, viewport, `PixelFormat::Rgba8888`),
  and a `DisplayOutput` whose `flush` swaps. Template: `programs/rg-ds-plus/src/gpu.rs`
  (GBM/KMS-specific; with SDL most of it disappears).
- Brick libs (V): `/usr/lib/libGLESv2.so` (PowerVR) exports 358 `gl*` incl. `glActiveTexture`;
  NEEDED `libIMGegl.so libsrv_um.so libglslcompiler.so libusc.so`. `/usr/trimui/lib/libSDL2-2.0.so.0`
  (2.30.8) NEEDS only libc/libm/libdl/libpthread/libgcc_s: it dlopens EGL/GLES itself; exports
  `SDL_GL_CreateContext/SwapWindow/SetSwapInterval/MakeCurrent`.

### PocketJS on the GPU (V, 2026-11-21, step 2 = GLES2 through SDL2)

- Code: branch `trimui-gpu` in `pocketjs/` (plan `docs/2026-11-21-pocketjs-sdl-gpu-plan.md`).
  `programs/trimui-brick/src/sdl.rs`: fullscreen 1024x768 SDL2 window, GLES 2.0 context,
  `pocket_gles2::Renderer`, flush = `SDL_GL_SwapWindow`. Input stays on evdev.
  GPU is the default; `--cpu` = step 1 path; `--vsync` = swap interval 1 (default 0).
  `launch.sh` appends the contents of `PocketJS.pak/args.txt` to the program's arguments, so the
  mode can be switched over adb (`echo --cpu > args.txt`) without a rebuild.
- Linking: `build.sh` pulls `libSDL2-2.0.so.0` + `libGLESv2.so` from the Brick once into
  `.pocket-build/trimui-brick/libs`; `build.rs` links `SDL2` + `GLESv2` and, for that cross
  build, sets RUNPATH `/usr/trimui/lib`. Without it a bare adb run fails:
  `libSDL2-2.0.so.0: cannot open shared object file` (adb shell has no `LD_LIBRARY_PATH`).
  zig's linker accepted the PowerVR lib's unresolved deps (`libIMGegl.so` etc.); no
  `--allow-shlib-undefined` needed. Laptop build links the laptop's own SDL2/GLESv2;
  `SDL_VIDEODRIVER=offscreen` gives a GLES context there (smoke test).
- **Measured** (hello app, one button held; fps = ticks / (end - start), startup included;
  CPU = `/proc/<pid>/stat` utime+stime over 5 s; validation files in
  `pocketjs/.pocket-build/validation/trimui-gpu/run1/`):

  | mode | fps | CPU (one core) |
  |---|---|---|
  | GPU, swap interval 0 (default) | 57.6 (1440 ticks / 25 s; ~60 without the 1 s startup) | **13%** |
  | GPU, `--vsync` (interval 1) | 59.0 (2421 / 41 s) | 13% |
  | CPU, `--cpu` | 20.6 (988 / 48 s) | 99% |

  Interval 1 did not halve the rate: no double pacing with the tick schedule. All three
  exited 0 on Menu. Menu+Vol changes brightness and the app stays on the GPU path
  (tried by hand). GPU frames match the CPU frame (fbcast capture, PSNR 65-69 dB = encoder
  noise; same layout, colours, orientation). fbcast captures the GPU path fine (SDL's mali
  driver presents through fb0).
- SDL's own stdout lines (`MALI_CreateWindow`, `SDL_UDEV_DEVICEADDED`...) land in `log.txt`
  after ours: C stdio buffers them until exit.

### PocketJS audio (V, 2026-11-21, step 3 = `audio.pcm` through SDL2 audio)

- Code: branch `trimui-audio` (from `trimui-gpu`) in `pocketjs/`, plan
  `docs/2026-11-21-pocketjs-sdl-audio-plan.md`. PocketJS's sound API is the `audio.pcm`
  capability (`contracts/spec/audio.ts`: `globalThis.audio`, up to 4 credit-based s16 streams
  at 44100/22050/11025 Hz, events `credit`/`underrun`/`ended`; the framework's
  `createWavPlayer` builds on it). Before this, only the PSP, Vita, web and sim hosts had it;
  the Rust runtime (`pocket-runtime` + `pocket-guest-rquickjs`) mounts only `ui`.
- `programs/trimui-brick/src/audio.rs`: `Mixer` (rings at source rate, integer upsample to
  44.1 kHz with linear interpolation, volume, events by state diffing, PSP's handle scheme
  `generation << 3 | slot`) behind `Arc<Mutex>`; SDL audio callback pulls `mix` (44100 Hz
  s16 stereo, 1024-frame buffer); `mount()` sets `globalThis.audio`. `main.rs` wraps
  `RquickjsGuest` in `AudioGuest`, which mounts `audio` after every guest initialize
  (`RquickjsGuest::with()` is public, so no engine change was needed). Audio opens in GPU and
  `--cpu` modes; if SDL audio fails the log says `audio: unavailable: <error>` and apps run
  silent. Host contract gained `audio.pcm`.
- Device: SDL uses ALSA (`libasound.so.2`, card `audiocodec`):
  `audio: SDL alsa 44100 Hz 2 ch, 1024 frames per buffer`.
- **Measured** (hello app: a beep per button, 14 pitches, through `createWavPlayer().loadPcm()`):
  beeps audible in both modes; app-side underruns 0; GPU mode 18% of one core with
  audio open (13% without), `--cpu` 102% at 20.5 fps; both exit 0 on Menu. Files in
  `pocketjs/.pocket-build/validation/trimui-audio/run1/`.
- **Underrun hunt (2026-11-22)**, probe `audiotest/` (SDL audio alone over adb, no display):
  - ALSA chain: `default` = plug → softvol ("Soft Volume Master", NextUI's volume) → dmix
    (`ipc_key 1111`) on `hw:audiocodec,0` 48 kHz, period 1024, buffer 8192 (`/etc/asound.conf`).
    SDL's buffer size only sets the dmix client; wake-ups come every slave period (21.3 ms), so
    callback gaps are multiples of it (42.7/64 ms at 2048 frames, 85/106 ms at 4096).
    `plughw:0,0` (bypassing dmix and the system volume) fails: `Operation not permitted`.
  - Probe alone: 0 underruns at 1024/2048/4096 (15-30 s each), also with fbcast running and with
    4 busy cores; 1 at 1024 with one busy core (gap 54 ms), 0 at 2048 with one busy core.
  - In the app (instrumented): mixer lock wait ≤ 49 us, mix ≤ 1.4 ms, but callback gaps up to 87 ms:
    TrimUI's SDL leaves `SDLAudioP2` at nice 0 / SCHED_OTHER (no nice -20, and the
    `SDL_THREAD_FORCE_REALTIME_TIME_CRITICAL` hint has no effect). Fix kept: the callback sets its
    own thread SCHED_RR 5 on first call (verified policy=2). Underruns per ~35 s run:
    1024: 3-4 → 2048: 3-4 → 2048+RR: 1 → 4096+RR: 2 (gap 126 ms; bigger buffers do not help,
    so 2048 stays). The remaining stalls are below the program (dmix/kernel under GPU load).
  - Audio now opens with an app's first stream: apps without sound never open the device.
  - **Fixed (2026-11-22): own ALSA output** replaced SDL audio: thread `pocket-audio`
    (SCHED_RR 5) opens ALSA `default` (softvol + dmix kept: system volume works) with
    `pocket_linux_alsa::Pcm::open_latency(…, 100 ms)` and writes 512-frame (11.6 ms) blocks, so
    ~100 ms stays queued (SDL refilled only after a whole period played). Result: 0 underruns
    in a 38 s beep run (log `audio: closed, 0 underruns`), no ALSA messages. Cost: sound starts up
    to ~100 ms after it is triggered. Added to `platforms/linux/alsa`: `open_latency`,
    `underruns()`. `build.sh` pulls `/usr/lib/libasound.so.2` too.
- Open (old note): ALSA logs `snd_pcm_recover) underrun occurred` 3-4 times per run (SDL's audio thread
  late for a 23 ms period; not audible). If clicks show up, try a 2048-frame buffer.
- **L2/R2**: the Brick reports them as ABS_Z/ABS_RZ (axes 2/5, -32768/32767), which the
  PocketJS evdev decoder dropped. Added `Decoder`/`Evdev::set_axis_buttons` in
  `platforms/linux/evdev` (an axis presses a button past the middle of its range); the
  program maps them to ZL/ZR (`0x0400`/`0x0800`). Verified on device.

## PSPMAN (ObsoleteSony's PSP music player, built with PocketJS)

- Closed source ("All rights reserved", no source commitment), PSP-only EBOOT; FLAC/MP3
  decoding (libFLAC, minimp3) is compiled into its native PSP host. A port is not
  possible; running the official build under PPSSPP is.
- Installed v0.1.0-alpha.8 (zip sha256 `09bc58c7…cfda4`, SHA256SUMS verified) on NextUI's
  PPSSPP memory stick: `Emus/tg5040/PSP.pak/PPSSPP/.config/ppsspp/PSP/GAME/PSPMAN/` (keeps
  `assets/japanese.pjpf` beside the EBOOT). Music: `.../ppsspp/PSP/MUSIC/` (a 20 s test tone,
  `pspman/test-tone.flac`). Launcher: `pspman/PSPMAN.pak` → `Tools/tg5040/PSPMAN.pak`, which
  execs `PSP.pak/launch.sh` with the EBOOT path. Works (2026-11-21).

## Pocket Nexus family: recon for the Brick (2026-11-21)

- **Pocket Applets** (`pocket-nexus/applets` + launcher `pocket-nexus/pocket-shell`, both public):
  PocketJS apps, one source built per device host contract (`.pocket` packages). Hacker News, X,
  YouTube, Discord and GitHub already declare a full-screen, buttons-only 480x272 layout
  (made for the PSP; d-pad focus + button legend). Networked applets need a PocketJS worker
  (`io.http`); the PSP host has none, so they are left out of PSP builds. On the 3DS/Tab5,
  Pocket Hub (macOS 15+, Apple silicon only) installs applets and makes their network
  requests. Pocket Shell's launcher is touch-first (3DS, Tab5); its PSP build runs the launcher
  alone. Omarchy Pocket (a Linux handheld host with its own daemon) exists; skipped by request.
- Applets on the Brick, details (clone at `applets/`, 443d243; its Pocket Shell eaffb89 pins
  PocketJS f4800cd, which our 21ac1ca is 3 commits ahead of):
  - Only 5 applets need nothing beyond buttons + glyphs + `net.http`: HN, GitHub, X, YouTube,
    Discord. The other 9 require the 3DS's touch screen (`display.auxiliary`,
    `input.touch.auxiliary`), `camera.photo` or `data.fs`.
  - On a 1-screen/no-touch/buttons target the resolver picks their `full-screen` presentation:
    480x272 `native` (one logical px = rasterDensity px and the viewport fills the panel).
    The Brick's 1024x768 cannot be that at density 2 (960x544), so a Brick applet host needs its
    own host contract (panel 960x544) and a program that letterboxes it in the 1024x768 window.
  - Network: applets' UI realms have none; the declared worker (`lib/net-worker.ts`) does
    `io.http`. `pocketjs/platforms/linux/worker` already runs it (`WorkerDomain` inside a
    program's own guest wrapper, `Exchange` = the program's HTTP transport).
  - **X, YouTube, Discord fetch "companion services"** (`https://companion.pocket/<name>/…`)
    that only Pocket Hub (macOS, Apple silicon) answers. HN uses only
    `hacker-news.firebaseio.com`; GitHub uses `api.github.com`, `github.com`,
    `avatars.githubusercontent.com` plus companions `store`, `images`, `glyphs`.
  - Omarchy Pocket (skipped) runs on the Anbernic RG DS Plus: the closest existing Linux applet host.
- **Applets running on the Brick (V, 2026-11-21)**, plan `docs/2026-11-21-pocket-applets-plan.md`,
  pocketjs branch `brick-applets`, applets local branch `brick` (device `trimui-brick` in
  `tools/build.ts`; its Pocket Shell's PocketJS checked out at our branch):
  - `pocket/build-applets.sh [--deploy]`: exports the `trimui-brick-applet` host contract
    (`programs/trimui-brick/applet/`, panel 960x544, logical 480x272 @2, `net.http`,
    `runtime.worker`), builds pocket-trimui-brick with it, compiles HN + GitHub with Pocket
    Shell's CLI, converts each `.pocket` variant to `.pkb` (`pocket/pocket-to-pkb.ts`), makes
    `Tools/tg5040/Hacker News.pak` and `GitHub.pak` (binary, app.pkb, hosts.txt, launch.sh).
  - Letterbox: the runtime needs display == panel (else `ProfileMismatch`), pocket-gles read
    regions in window space (`InvalidTarget`): added `TargetConfig::viewport_regions` to
    `devices/gles/pocket-gles`; the program clears the borders itself.
  - HTTPS: `ureq` 2 + rustls + webpki-roots (the Brick has no CA bundle; its curl 7.54.1 fails
    with `(60) SSL certificate problem`), one thread per request, no redirects, only
    `hosts.txt` hosts, transport headers (`host`, `content-length`, ...) dropped (automated
    security review: Host-header allowlist bypass).
  - **Hacker News works**: live top stories, 59 fps, exit 0 (capture in
    `pocketjs/.pocket-build/validation/brick-applets/run1/`). GitHub opens on a Sign In screen
    (QR + "Enter Token": a personal access token typed with the on-screen keyboard).
  - The audio device opens for every app; with no sound playing ALSA still logs underruns.
- **MicroTS running on the Brick (V, 2026-11-21)**, plan `docs/2026-11-21-microts-brick-plan.md`,
  pocketjs branch `brick-microts` (from `brick-applets`):
  - `apps/solid-aot-lab` compiled to Rust by `pocket compile --aot` against the applet host
    contract (480x272 @2; config `apps/solid-aot-lab/trimui-brick.host.config.ts`, beside the app
    because an entry may not leave its config's folder). Output: app Rust, styles, fonts baked at
    density 2, `include.rs` (`TICK_HZ`, `load_fonts`). The compiler needs the UI core as wasm
    (`bun tools/wasm.ts` → `platforms/web/pocketjs.wasm`; rustup target wasm32 for 1.98.1).
  - `pocket-trimui-brick --features aot` (`TRIMUI_BRICK_AOT_GENERATED=<dir>`): `src/aot.rs`
    makes the generated app the runtime's guest (`microts::runtime::AotGuest`, `BrickHost`) and
    boots it with `Runtime::boot_aot_deferred`; no package, no QuickJS. Same display/GPU/input.
  - `pocket/build-microts.sh [--deploy]` → `Tools/tg5040/MicroTS Lab.pak`.
  - **Works**: renders, input works (value 2 after presses), 59 fps (4066 ticks / 69 s),
    18% of one core (JS hello with audio: 18%), exit 0. Capture in
    `pocketjs/.pocket-build/validation/brick-microts/run1/`.
- **Pocket3D**: not one engine. Device kernels for GE (PSP), GXM (Vita), PICA200 (3DS) plus
  desktop wgpu; each game owns its renderers. Runnable game with source: OpenStrike's Pocket3D
  port (`pocket-nexus/openstrike/ports/pocket3d`, MIT): Rust sim `openstrike-core`, HUD and
  rules as a PocketJS app in a QuickJS guest (`pocket-mod`), renderers incl. GLES2 (Nokia E7,
  `openstrike-symbian`). Maps are cooked at build time from the player's own Counter-Strike
  1.6 / Half-Life BSP+WAD files. Brick GPU libs: `libGLESv2` (ES3 entry points present),
  `libGLES_CM` (ES1), `libEGL`; no Vulkan. Pocket3D License = MIT + title card on
  distributed 3D products.
- **MicroTS** (`microts/`, in development): AOT compiler, Solid TSX/Vue views (+ optional
  compiled TS models) to Rust that drive the retained UI core without QuickJS. Existing AOT
  hosts: `programs/gba`, `programs/ipodnano`. Demo app: `apps/solid-aot-lab`.

## Plan

1. Pull NextUI Docker toolchain (or the TrimUI SDK), build an SDL2 hello-world for aarch64.
2. Get a shell on the device (Knulli SSH is the known-good path).
3. Run the hello-world on device; record exact SDK versions, display size, input devices
   (`/dev/input/*`), and how the GPU is exposed.
4. Then decide: CFW fork (check licenses) vs PocketJS port vs plain SDL2 apps.

## Open questions

- [x] Toolchain gcc / glibc / SDL2 versions (see Toolchain).
- [ ] Confirm the tg5040 toolchain's binaries run on the Brick (run `hello/`).
- [ ] Stock firmware app format (confirm `launch.sh` + `config.json`).
- [x] Shell: root ADB over USB under NextUI. [ ] UART pads.
- [ ] Does NextUI/MinUI replace anything outside userspace?
- [ ] MinUI license (fallback base if NextUI's noncommercial license is a problem).

## Log

- 2026-11-21: Initial research (this file).
- 2026-11-21: `hello/` SDL2 hello-world. `make` cross-builds in the container; output is
  `ELF 64-bit aarch64, interpreter /lib/ld-linux-aarch64.so.1`, needs only
  `libSDL2-2.0.so.0` + `libc.so.6`, max symbol GLIBC_2.17. `make host` native build runs
  fine headless (`SDL_VIDEODRIVER=offscreen ./hello-host 1`). Not yet run on the device.
  On device it logs SDL version, video driver, display mode, renderer and every input
  event to `log.txt`, then auto-exits after 30 s.
- 2026-11-21: Device runs NextUI. `make pak` builds copy-ready `hello/Hello.pak/`.
- 2026-11-21: Found root ADB over USB. Pushed Hello.pak to `/mnt/SDCARD/Tools/tg5040/`.
  Collected on-device facts (see Device). Waiting on first run from the Tools menu.
- 2026-11-21: Hello runs 1 + 2 from Tools menu: works. mali + opengles2, 1024x768@60.
  Input map recorded (see Device). Select=9, Start=10 contradicts NextUI's table.
  Hello now also changes colour on D-pad and L2/R2.
- 2026-11-21: PocketJS step 1 done (plan `docs/2026-11-21-pocketjs-fbdev-plan.md`): hello app
  runs from Tools → PocketJS at ~21 fps on CPU/fbdev, all buttons + Menu quit verified on device.
  Code review: one important bug fixed (Menu+Vol), five minor ones left for later (listed under PocketJS section).
  Merged into local `main` of `pocketjs/` (632a5cb..0c87e51, fast-forward), branch deleted.
  Upstream PR not opened. Repo rules for one: see `pocketjs/CLAUDE.md`; no PR template.
- 2026-11-21: PocketJS step 2 (GPU) on branch `trimui-gpu` (kept, not merged; 52d5b99..2b98c79): GLES2 through SDL2, ~60 fps at 13%
  of one core (CPU path: 21 fps at 99%). `--cpu`/`--vsync` A/B via `args.txt`.
- 2026-11-21: Steps 2 + 3 merged into local `main` of `pocketjs/` (fast-forward 0c87e51..326832c),
  branches `trimui-gpu`/`trimui-audio` deleted. No upstream pull. PSPMAN works under PPSSPP.
- 2026-11-21: PocketJS step 3 (audio) on branch `trimui-audio`: `audio.pcm` through SDL2
  audio (ALSA), beeps verified in GPU and `--cpu` modes; L2/R2 mapped to ZL/ZR. PSPMAN
  installed under PPSSPP (Tools → PSPMAN), untested.
- 2026-11-22: `brick-fixes` merged into local `main` (fast-forward c07d161..12f554e, plus the
  missed Cargo.lock entry for pocket-linux-alsa), branch deleted, nothing pushed.
- 2026-11-22: Branch `brick-fixes`: audio opens with the first stream; own ALSA thread (0
  underruns); one 512x384 contract for apps, applets (HN/GitHub full-screen patched locally to
  admit 512x384) and MicroTS Lab: every app fills the whole 1024x768 panel.
- 2026-11-21: Applets + MicroTS merged into local `main` of `pocketjs/` (fast-forward
  326832c..c07d161), branches `brick-applets`/`brick-microts` deleted. `applets/` keeps its local
  `brick` branch (its Pocket Shell's PocketJS points at our tree; nothing pushed).
- 2026-11-21: Pocket Applets: Hacker News works on the Brick (GitHub stops at token sign-in;
  not pursued). MicroTS: the AOT lab runs compiled, no JS engine, 59 fps / 18% CPU.
  Branches `brick-applets`, `brick-microts` in `pocketjs/`; `brick` in `applets/` (local).
- 2026-11-21: Adopted SDL GameController (Xbox 360) naming + `SDL_GAMECONTROLLERCONFIG`
  override in `launch.sh` for Select/Start. hello prints GUID + active mapping at startup,
  before video init, so `SDL_VIDEODRIVER=none ./hello` over adb checks it headless
  (device SDL has only the `mali` video driver: no dummy/offscreen).

- 2026-11-30: Upstream draft PR https://github.com/pocket-nexus/pocketjs/pull/778. Fork `vuksavic/pocketjs` (remote `fork`), branch
  `feat/trimui-brick` on upstream `1b92280`: letterbox path and the pocket-gles `viewport_regions`
  change dropped (contract fills the panel), MicroTS build fixed for upstream's generator
  (`extern crate alloc`), `tools/trimui-brick.ts` (`libs`/`build`/`pak`) + program README +
  in-repo `launch.sh`. Host checks green; device re-run of `b0091ac`: PocketJS 57.6 fps 0 underruns,
  HN 60 fps, MicroTS 58.6 fps, all exit 0, picture checked by eye. PR body:
  `pocket/pr-trimui-brick.md`; logs in `pocketjs/.pocket-build/validation/feat-trimui-brick/run1/`.
- 2026-11-30: This directory became its own git repo. The clones moved out: `pocketjs/` →
  `~/Projects/pocketjs`, `applets/` → `~/Projects/pocket-applets` (older entries above still say
  `pocketjs/` and `applets/`). `pocket/*.sh` now wrap pocketjs's `tools/trimui-brick.ts` via
  `pocket/env.sh` (`POCKETJS_DIR`, `POCKET_APPLETS_DIR`); `pocket/launch.sh` dropped (lives in
  pocketjs `programs/trimui-brick/launch.sh`). All three scripts rebuilt the paks after the move.
- 2026-12-19: D9 typing screen in SDL2 (`d9/sdl`) and PocketJS (`d9/pocket`), plan
  `docs/2026-12-19-d9-plan.md`. Both run from Tools. Load, in percent of one core: SDL 0 idle and
  5 while typing, PocketJS 13. Checked with events written to `/dev/input/event3`, not with
  thumbs: all ten keys, `hello` in both modes, shift, delete, digit, space, A held through the
  launch types nothing, Menu+Vol stays in the app, Menu quits to NextUI. Still open: that the
  printed Y/X/A/B sit on codes 307/308/305/304, which needs a person pressing them.
  - Which of the two feels faster is not decided yet.
  - SDL_ttf text is expensive: redrawing 30 strings every frame took 49% of a core, so the SDL app
    draws only when something changed. BusyBox `top` shows the share of all cores, not of one.
  - Holding Vol first and then pressing Menu is also a brightness shortcut, so the SDL app checks both
    orders. SDL itself delays a Menu release until 250 ms after the press.
  - JSX text collapses double spaces; `{"a  b"}` keeps them.
  - The toolchain image has SDL2_ttf's library and header but no `SDL2_ttf.pc`: link `-lSDL2_ttf`.
  - SDL reports buttons already held at launch as presses in the first event batch.
  - This adbd has no `exec-out`: copy `/dev/fb0` to a file, then `adb pull`. A static binary from the
    toolchain image stops with `FATAL: kernel too old`; dynamic ones run.
- 2026-12-19: Notepad (`notepad/`, SDL2) on top of D9: list of notes, typing screen, automatic saving
  to `/mnt/SDCARD/Notes/*.txt`. Run on the Brick with events written to `/dev/input/event3`: new
  note, new line, automatic save, Start + up, save on leaving, delete with its question, quit. The SD card is
  mounted `vfat` with `sync`; writing a small file with fsync and renaming it takes about 40 ms.
  - All our Brick apps are gray now. The four SDL colors are in `d9/sdl/screen.h`.
  - NextUI lists a new pak only after leaving Tools and entering it again.
- 2026-12-20: MeshCore client (`meshcore/`, SDL2) for a companion radio on USB.
  - (V) The Brick's second USB-C port is a USB host all the time (controllers `5200000.ehci1` and
    `5200000.ohci1`) and powers a Heltec V3. `adb` on the first port keeps working. The kernel has
    `cp210x`, `ch341`, `ftdi_sio` and `pl2303` built in but no `cdc_acm`, so boards with native USB
    serial get no `/dev/ttyACM*`.
  - (V) The Heltec V3 (CP2102, `/dev/ttyUSB0`, 115200) is not restarted by opening the port.
  - SDL2 and not PocketJS: PocketJS on the Brick has no serial port, and its network calls only go to
    HTTPS hosts.
  - (V) Sent from the Brick to another radio and confirmed by it within 2 s. Load while idle: 0.35% of one core,
    13 MB of memory.
  - Laptop tests with a quick press of Menu need it held for over 250 ms: SDL3 (under sdl2-compat) holds
    back the release of the guide button.
- 2027-01-02: MeshCore got menus, automatic retries, rooms, repeaters and the radio's settings.
  - (V) With a Heltec V3 on the Brick, only reading: settings, contacts, noise and firmware load. Sending, announcing and
    questions to other nodes ran only against a pretend radio.
  - (V) The time in a contact's announcement comes from that node's clock. One repeater's was more than two years behind. "Last heard" uses
    `lastmod`, which our radio's clock sets.
  - Changing a contact (`CMD_ADD_UPDATE_CONTACT`) without its last field sets `lastmod` to now, so flags are written with it.
  - The radio passes on packets it hears (0x88) only up to its frame limit, so long channel messages can't show who
    repeated them.
- 2026-12-31: Radio (`radio/`, SDL2) for an RTL-SDR dongle. Only run on the laptop so far. Design in
  `docs/2026-12-31-radio-design.md`.
  - The driver's CMake files always make a shared library, and that fails with a static `libusb`: `radio/deps.sh` compiles
    its sources directly.
  - `rtl_433` ignores signals below about -12 dB unless it gets `-Y autolevel`. With it, a made-up sensor at -22 dB decoded.
  - CPU time on the laptop at 960 kS/s, in percent of one core: spectrum 0.8, burst finder 0.8, broadcast FM 3.4, other
    modes 1.7. To be measured on the Brick.
  - (V) On the Brick, from recordings: `rtl_433` decoded 7 s at 250 kS/s in under 1 s, and `radio-dab` 11.7 s of DAB+ at
    2.048 MS/s in about 2.6 s.
  - `adb shell` lacks the `LD_LIBRARY_PATH` that NextUI gives its paks, and the Brick's SDL has no `dummy` video driver.
  - `multimon-ng` does not flush its FLEX lines, so through a pipe they came late: `radio/multimon-ng.patch`.
- 2026-12-31: Terminal (`terminal/`, SDL2 and libvterm), with OpenSSH, tmux, btop and pfetch built for the Brick.
  - (V) Tested on the Brick by writing button events to `/dev/input/event3`, which NextUI and the apps take
    for the real pad, and by reading pictures from `/dev/fb0` at its `yoffset`.
  - (V) Endless output (`yes`) takes 19% of the processor, btop on screen about 1%. Ctrl+C stops the output within
    100 ms, 60 times out of 60.
  - The Brick has no locale, no `/etc/fstab` and no `stty`. The pak brings `C.UTF-8` (`LOCPATH`), which tmux
    needs, and tells btop not to read `fstab`, or its disk list stays empty.
  - `/etc/profile` resets `PATH`, so tmux must not start login shells, or the programs of the pak are gone inside it.
  - SDL_ttf is 2.0.14: no functions for characters above U+FFFF, only the UTF-8 ones draw them.
  - The adbd on the Brick has no `adb reverse`. `adb forward` works.
  - The Monaco 9 and 12 files keep the character codes of the old Mac OS, so `°` came out as `∞`.

## Sources

- https://knulli.org/devices/trimui/brick/
- https://knulli.org/configure/ssh/
- https://knulli.org/guides/firmware-extraction/A133-firmware-extract/
- https://github.com/trimui
- https://github.com/trimui/toolchain_sdk_smartpro
- https://github.com/LoveRetro/NextUI
- https://raw.githubusercontent.com/LoveRetro/NextUI/main/makefile.toolchain
- https://github.com/LinuxDroidMaster/TrimUI-Brick-101
- https://github.com/pocket-nexus/pocketjs
- https://pocketjs.pocket.nexus/docs/architecture/
- https://pocketjs.pocket.nexus/docs/platform-contracts/
- https://newreleases.io/project/github/TheGammaSqueeze/GammaOSNext/release/v1.4.1-TRIMUIBRICK
