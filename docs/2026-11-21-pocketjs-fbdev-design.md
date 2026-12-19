# PocketJS on the TrimUI Brick, step 1: CPU rendering on fbdev

Status: draft for approval (2026-11-21). Facts referenced here are in `../NOTES.md`.

## Intent

Get PocketJS apps running on the Brick under NextUI, launched from the Tools menu like
any other pak. Step 1 uses the existing CPU-rendering Linux path; GPU rendering is a later
step and is out of scope here (user's decision).

## Goals

- A PocketJS sample app renders full-screen on the Brick via `/dev/fb0`.
- Brick controls work: D-pad, face buttons, L1/R1, Start, Select.
- **Menu** quits back to NextUI.
- Repeatable build + deploy from this laptop: one command to build, `adb push` to deploy.
- Record what we measure (frame rate, startup time, log output) in `NOTES.md`.

## Non-goals (this step)

- GPU / GLES2 rendering (next step).
- Audio (`--features alsa`), L2/R2 (they are `ABS_Z`/`ABS_RZ` axes, not keys), volume keys.
- Writing our own app; upstreaming to pocket-nexus.

## Constraints (verified on device)

- Display: fbdev only, `/dev/fb0` 1024x768 32 bpp, virtual 1024x16384 (paged). `card0` is
  the PowerVR GPU (`pvrsrvkm`), so the program's DRM attempt will fail and it falls back to fbdev.
- Input: `/dev/input/event3` "TRIMUI Player1". Key codes: 304 bottom (printed B),
  305 right (printed A), 307 left (Y), 308 top (X), 310 L1, 311 R1, 316 Menu (`BTN_MODE`),
  317 Select (`BTN_THUMBL`), 318 Start (`BTN_THUMBR`). D-pad = `ABS_HAT0X/Y`.
- Device glibc 2.33, aarch64. NextUI paks live in `/mnt/SDCARD/Tools/tg5040/<Name>.pak/`.

## Approaches considered

1. **linux-kms unchanged.** Zero code, but Start/Select are dead (its default table expects
   314/315) and there's no exit except SIGTERM. Fine for a first boot test, not as a pak.
2. **Patch `programs/linux-kms` in place** (keymap + exit). Smallest diff, but turns the
   generic program into a Brick-only one.
3. **New `programs/trimui-brick`, copied from linux-kms** (~305 lines), with its own key
   table via `Evdev::set_keymap` and a Menu-to-quit, mirroring how `programs/rg-ds-plus`
   carries its own table. **Picked** (my call): it's the repo's per-device pattern, and the
   later GPU step becomes a change to this same program instead of a second port.

## Design

- **Program** `pocketjs/programs/trimui-brick`: linux-kms copy. Changes only:
  - Brick keymap: 304 CROSS, 305 CIRCLE (confirm, matches rg-ds-plus "A confirms"),
    307 SQUARE, 308 TRIANGLE, 310 LTRIGGER, 311 RTRIGGER, 317 SELECT, 318 START.
    Face buttons are positional, the same as the default table.
  - Menu (316) stops the main loop the same way SIGTERM does.
- **Host contract** `pocket.host.json`: platform linux, form takeover, 60 Hz,
  panel 1024x768, logical viewport 512x384 at raster density 2 (same as rg-ds-plus; sane UI
  scale on a 3.2" screen), capabilities `input.buttons`, `text.glyphs.baked`.
- **App**: one existing sample from `pocketjs/apps/` that works buttons-only and is
  admitted by this host contract. Builder picks; fall back to the smallest that compiles.
- **Build**: Rust cross-compile to `aarch64-unknown-linux-gnu` with glibc pinned at or
  below 2.33, using `cargo-zigbuild` (the repo's documented route for rg-ds-plus). Needs
  the aarch64 Rust target, zig, cargo-zigbuild, and `bun install` in the repo for the
  `pocket` CLI. The bundle (`.pkb`) is built with `bun tools/pocket.ts compile`.
- **Pak** `Tools/tg5040/PocketJS.pak/`: `launch.sh`, the program binary, `app.pkb`.
  `launch.sh` runs it with `--package app.pkb --fb /dev/fb0 --input /dev/input/event3`,
  logging to `log.txt`.
- **Check first**: run `--check` on device over adb (admission only, no devices opened)
  before the first real launch.

## Left to the builder

- Which sample app; exact Menu-to-quit mechanics; zig install route (package vs pip).
- Whether fbdev needs the visible page (`yoffset`) reset, if NextUI leaves it paged.

## Risks

- CPU raster at 1024x768 on 4x A53 may be slow for animated apps. Measure, don't fix, here.
- fbdev without vsync: possible tearing. Acceptable for step 1.
