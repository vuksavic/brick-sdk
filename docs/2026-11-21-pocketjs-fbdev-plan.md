# PocketJS on the TrimUI Brick (fbdev, CPU) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A PocketJS app runs full-screen on the Brick from NextUI's Tools menu, driven by the Brick's buttons, and Menu returns to NextUI.

**Architecture:** New program `programs/trimui-brick` in our PocketJS clone, copied from `programs/linux-kms` and trimmed to fbdev + evdev, with a Brick key table and a Menu-to-quit input wrapper. A small product app (`programs/trimui-brick/hello`) is compiled against the Brick host contract. A shell script cross-builds both and assembles a NextUI pak deployed over adb.

**Tech Stack:** Rust 1.98.1 (repo pin), cargo-zigbuild + zig (target `aarch64-unknown-linux-gnu.2.33`), bun + `tools/pocket.ts`, Solid, adb.

**Spec:** `/home/vuk/Projects/trimui-brick/docs/2026-11-21-pocketjs-fbdev-design.md`. Device facts: `/home/vuk/Projects/trimui-brick/NOTES.md`.

**Deviation from the spec (needs the user's OK):** the spec says "use an existing sample app" and lists "writing our own app" as a non-goal. Every sample in `apps/` declares builtin hosts and a PSP-style viewport (`fixed: { logical: [480, 272], presentation: "integer-fit" }`), while the Brick contract offers 512x384 `native`. So Task 3 adds a ~40-line test app instead: one screen that highlights held buttons. It doubles as the on-device button check.

## Global Constraints

- Repo: `/home/vuk/Projects/trimui-brick/pocketjs` (shallow clone of pocket-nexus/pocketjs @ 21ac1ca). Work on branch `trimui-brick`.
- Do not modify `programs/linux-kms`, `platforms/`, `engine/`, `devices/` or `framework/`. Only add `programs/trimui-brick/**` and one line in the root `Cargo.toml` members.
- Device: aarch64, glibc 2.33, `/dev/fb0` 1024x768 32 bpp (B@0 G@8 R@16), virtual 1024x16384, NextUI leaves `yoffset` 768. Gamepad evdev name `TRIMUI Player1` (currently `/dev/input/event3`).
- Host contract, verbatim: `format` `pocket-host/2`, `id` `trimui-brick`, `platform` `linux`, `form` `takeover`, `cadences` `[60]`, `display.logicalViewports` `[[512, 384]]`, `display.presentations` `["native"]`, `display.rasterDensity` `2`, `display.animation` `"composited"`, `panel.primary` `[1024, 768]`, `capabilities` `["input.buttons", "text.glyphs.baked"]`.
- Brick keymap (`(evdev code, btn)`): 304 CROSS, 305 CIRCLE, 307 SQUARE, 308 TRIANGLE, 310 LTRIGGER, 311 RTRIGGER, 317 SELECT, 318 START. D-pad is the hat (handled by the evdev crate already). 316 (Menu, `BTN_MODE`) = quit.
- Pak: `/mnt/SDCARD/Tools/tg5040/PocketJS.pak/` containing `launch.sh`, `pocket-trimui-brick`, `app.pkb`. Logs to `log.txt` beside them.
- Out of scope: GPU, audio, L2/R2 (`ABS_Z`/`ABS_RZ`), volume keys, DRM.

## Review Focus

1. **Gamepad not at event3** (node order changes after a reboot or a plugged device): input must still work. `launch.sh` resolves the device by name; Task 4 checks the resolver on the device.
2. **Bundle/binary contract mismatch** (app compiled against an older host export): must fail at build time with admission's message, not as a black screen on the device. Task 4's `build.sh` runs host-side `--check` before packaging.
3. **App drawing on the hidden fb page** (NextUI leaves `yoffset` at 768): the app must be visible. Task 4 verifies with a `screen/fbcast` capture.
4. **Menu must never reach the app**, and quitting must exit with code 0 so NextUI redraws its menu. Task 2 unit-tests the bit stripping; Task 4 checks the exit on the device.
5. **Startup failure** (missing `app.pkb`, admission error, fbdev open error) must end the process with the error in `log.txt`, not leave a frozen screen. Task 4 checks a deliberately broken run over adb.

---

### Task 1: Cross toolchain proven on the unmodified linux-kms

**Files:** none in the repo (toolchain only). Record versions in `NOTES.md` (PocketJS section).

**Interfaces:**
- Produces: shell env used by every later task: `PATH` includes the zig directory; `cargo zigbuild` works; `bun tools/pocket.ts` works; `rustup` target `aarch64-unknown-linux-gnu` installed for toolchain 1.98.1.

- [ ] **Step 1:** `cd /home/vuk/Projects/trimui-brick/pocketjs && git switch -c trimui-brick`
- [ ] **Step 2:** `rustup target add aarch64-unknown-linux-gnu` (run inside the repo so it applies to the pinned 1.98.1). Expected: target listed by `rustup target list --installed`.
- [ ] **Step 3:** `uv tool install cargo-zigbuild --with ziglang`, then `ZIG=$(find "$(uv tool dir)/cargo-zigbuild" -name zig -type f -perm -u+x | head -1); export PATH="$(dirname "$ZIG"):$PATH"`. Expected: `zig version` prints a version and `cargo zigbuild --help` works.
- [ ] **Step 4:** `bun install` in the repo. Note: only packages in `package.json` `trustedDependencies` (line 306) run install scripts. If `bun tools/pocket.ts --help` fails because the local bun is 1.3.9 and `.bun-version` pins 1.4.2, run `bun upgrade` and retry.
- [ ] **Step 5:** Export the linux-kms profile and build linux-kms for the Brick:
  `bun tools/pocket.ts host export --config programs/linux-kms/pocket.host.config.ts --out .pocket-build/linux-kms/profile`, then
  `POCKETJS_PROFILE_RS=$PWD/.pocket-build/linux-kms/profile/pocket_profile.rs cargo zigbuild --release -p pocket-linux-kms --target aarch64-unknown-linux-gnu.2.33 --target-dir .pocket-build/linux-kms/cargo`.
  Expected: `file .pocket-build/linux-kms/cargo/aarch64-unknown-linux-gnu/release/pocket-linux-kms` says `ARM aarch64`.
- [ ] **Step 6:** `adb push` that binary to `/tmp/` and run `/tmp/pocket-linux-kms --help` over `adb shell`. Expected: the usage line prints (proves glibc 2.33 compatibility and dynamic linking).
- [ ] **Step 7:** Add the zig/cargo-zigbuild/bun versions and the PATH recipe to `NOTES.md`. No repo commit (nothing changed in the repo).

### Task 2: `programs/trimui-brick` program with Brick keymap and Menu quit

**Files:**
- Create: `programs/trimui-brick/Cargo.toml` (from linux-kms: package `pocket-trimui-brick`, description "PocketJS TrimUI Brick program (fbdev + evdev)"; drop the `alsa` feature and the `pocket-linux-drm`/`pocket-linux-alsa` deps)
- Create: `programs/trimui-brick/build.rs` (identical to linux-kms)
- Create: `programs/trimui-brick/pocket.host.json` (Global Constraints contract)
- Create: `programs/trimui-brick/pocket.host.config.ts` (from linux-kms: capabilities `["input.buttons", "text.glyphs.baked"]`, package `pocket-trimui-brick`, `sourceInputs` platforms `hooks`, `fbdev`, `evdev` only, copy `cargo/release/pocket-trimui-brick`)
- Create: `programs/trimui-brick/src/main.rs` (from linux-kms main.rs)
- Modify: `Cargo.toml` members: add `"programs/trimui-brick",` after `"programs/rg-ds-plus",` (line 88)

**Interfaces:**
- Consumes: Task 1 env.
- Produces: binary `pocket-trimui-brick` with CLI `[--package app.pkb] [--fb /dev/fb0] [--input /dev/input/eventN]... [--frames N] [--check | --headless]`; exit 0 on Menu/SIGTERM/SIGINT, 1 with `pocket-trimui-brick: <error>` on stderr otherwise.
- In `main.rs`: `const BRICK_KEYMAP: &[(u16, u32)]` (the Global Constraints table, excluding 316), `const QUIT: u32 = 1 << 31` (outside every `btn::*` bit; mapped from 316 in the keymap passed to `set_keymap`), `fn take_quit(frame: &mut InputFrameBuilder) -> bool` (clears `QUIT` from `frame.buttons`, returns whether it was set), `struct MenuQuits(pocket_linux_evdev::Evdev)` implementing `InputSource` by delegating `classes`/`poll`, then `if take_quit(frame) { STOP.store(true, Ordering::Relaxed) }`.
- `INPUT_CLASSES` = `InputClasses::BUTTONS` only (the Brick has no pointer/touch).
- `fn keymap_with_quit() -> Vec<(u16, u32)>`: `BRICK_KEYMAP` plus `(316, QUIT)`.
- Display: fbdev only (`pocket_linux_fbdev::open`, default `/dev/fb0`); remove DRM, `--card`, `--pcm-test`. Every evdev device gets `set_keymap(&keymap_with_quit())` and is wrapped in `MenuQuits`.

- [ ] **Step 1:** Create `pocket.host.json` and `pocket.host.config.ts`, add the workspace member, then export: `bun tools/pocket.ts host export --config programs/trimui-brick/pocket.host.config.ts --out .pocket-build/trimui-brick/profile`. Expected: `.pocket-build/trimui-brick/profile/pocket_profile.rs` exists and contains `viewport: [1024, 768]` and `density: 2`.
- [ ] **Step 2:** Create `Cargo.toml`, `build.rs`, and `src/main.rs` as a straight copy of linux-kms with only the package/name changes. Write these failing tests in `main.rs`'s test module (keep linux-kms's `drivers_reject_display_and_input_facts_they_cannot_honor`):

```rust
fn report(d: &mut pocket_linux_evdev::Decoder) -> InputFrameBuilder {
    d.event(0, 0, 0);
    let mut f = InputFrameBuilder::new();
    d.append(&mut f);
    f
}
fn brick() -> pocket_linux_evdev::Decoder {
    let mut d = pocket_linux_evdev::Decoder::new([512, 384], [AxisRange { min: 0, max: 1 }; 2], 0, 16).unwrap();
    d.set_keymap(&keymap_with_quit());
    d
}
#[test]
fn brick_select_start_and_face_buttons_map_by_position() {
    let mut d = brick();
    for code in [317, 318, 305, 304] { d.event(1, code, 1); }
    assert_eq!(report(&mut d).buttons, btn::SELECT | btn::START | btn::CIRCLE | btn::CROSS);
}
#[test]
fn menu_sets_quit_and_never_reaches_the_guest() {
    let mut d = brick();
    d.event(1, 316, 1);
    d.event(1, 305, 1);
    let mut f = report(&mut d);
    assert!(take_quit(&mut f));
    assert_eq!(f.buttons, btn::CIRCLE);
    assert!(!take_quit(&mut f));
}
```
  (`AxisRange` is `pocket_linux_evdev::AxisRange`, `Copy`; `btn` is `pocket_spec::btn`.)
- [ ] **Step 3:** Run `POCKETJS_PROFILE_RS=$PWD/.pocket-build/trimui-brick/profile/pocket_profile.rs cargo test -p pocket-trimui-brick`. Expected: FAIL to compile (`keymap_with_quit`, `take_quit` not defined).
- [ ] **Step 4:** Implement the Interfaces above in `main.rs`: keymap consts, `keymap_with_quit`, `take_quit`, `MenuQuits`, buttons-only `INPUT_CLASSES`, fbdev-only display, removal of DRM/alsa/pcm-test, help text and error prefix renamed to `pocket-trimui-brick`.
- [ ] **Step 5:** Re-run Step 3's command. Expected: 3 tests pass. Also `cargo clippy -p pocket-trimui-brick` (same env) is clean.
- [ ] **Step 6:** Cross-build: `POCKETJS_PROFILE_RS=... cargo zigbuild --release -p pocket-trimui-brick --target aarch64-unknown-linux-gnu.2.33 --target-dir .pocket-build/trimui-brick/cargo`. Expected: aarch64 ELF.
- [ ] **Step 7:** Commit: `git add Cargo.toml programs/trimui-brick && git commit -m "feat(trimui-brick): fbdev program with Brick keymap and Menu quit"`

### Task 3: Hello product app for the Brick contract

**Files:**
- Create: `programs/trimui-brick/hello/pocket.host.config.ts`: `defineHostConfig({ host: "../pocket.host.json", app: { id: "dev.trimui-brick.hello", title: "PocketJS on the Brick", version: "0.1.0", entry: "main.tsx", output: "brick-hello", framework: "solid", viewport: { logical: [512, 384], presentation: "native" }, features: ["input.buttons", "text.glyphs.baked"] } })`
- Create: `programs/trimui-brick/hello/main.tsx` (same as `tests/esp-idf/examples/smoke/main.tsx`)
- Create: `programs/trimui-brick/hello/app.tsx`

**Interfaces:**
- Consumes: Task 2's `pocket.host.json`.
- Produces: `.pocket-build/trimui-brick/app.pkb`.
- `app.tsx`: full-screen view with a title, a line "Menu quits", and a grid of labels for UP DOWN LEFT RIGHT CROSS CIRCLE SQUARE TRIANGLE L1 R1 SELECT START that highlight while held. Use `onButtonPress` from `@pocketjs/framework/lifecycle` with `BTN` from `@pocketjs/framework/input` (pattern: `apps/stats/app.tsx:164`); `Text`/`View` from `@pocketjs/framework/components`. Track held state from the callback's second argument (`buttons`).

- [ ] **Step 1:** `bun tools/pocket.ts check --config programs/trimui-brick/hello/pocket.host.config.ts`. Expected: FAIL (files missing).
- [ ] **Step 2:** Create the three files.
- [ ] **Step 3:** Re-run Step 1. Expected: pass. Then `bun tools/pocket.ts compile --config programs/trimui-brick/hello/pocket.host.config.ts --output .pocket-build/trimui-brick/app.pkb`.
- [ ] **Step 4:** Host admission: build the host binary (`POCKETJS_PROFILE_RS=... cargo build -p pocket-trimui-brick --target-dir .pocket-build/trimui-brick/host`) and run `.../host/debug/pocket-trimui-brick --check --package .pocket-build/trimui-brick/app.pkb`. Expected: `package admitted: ... (trimui-brick, ...)`.
- [ ] **Step 5:** Headless smoke on the laptop: `... --headless --frames 3 --package .pocket-build/trimui-brick/app.pkb`. Expected: `completed 3 logical ticks; 1024x768; trimui-brick`.
- [ ] **Step 6:** Commit: `git add programs/trimui-brick/hello && git commit -m "feat(trimui-brick): hello app showing held buttons"`

### Task 4: Build script, NextUI pak, and on-device verification

**Files:**
- Create: `/home/vuk/Projects/trimui-brick/pocket/build.sh` (outside the repo)
- Create: `/home/vuk/Projects/trimui-brick/pocket/launch.sh`
- Modify: `/home/vuk/Projects/trimui-brick/NOTES.md` (results + log entry)

**Interfaces:**
- Consumes: Tasks 1-3 commands (host export, cargo zigbuild, compile, host `--check`).
- `build.sh` (bash, `set -euo pipefail`): runs export → host `--check` build → compile `app.pkb` → host `--check` (Review Focus 2: abort on failure) → zigbuild → assembles `pocket/PocketJS.pak/{launch.sh,pocket-trimui-brick,app.pkb}`. With `--deploy`, it also runs `adb push PocketJS.pak /mnt/SDCARD/Tools/tg5040/`.
- `launch.sh` (busybox sh): `cd "$(dirname "$0")"`, resolve the gamepad by name (Review Focus 1), run the program with `--package app.pkb --fb /dev/fb0 --input "$dev"` and log stdout/stderr to `log.txt`. Resolver, exact:

```sh
dev=$(awk '/^N: Name="TRIMUI Player1"/{f=1} f && /^H: Handlers=/{for(i=1;i<=NF;i++) if($i ~ /^event/){print "/dev/input/" $i; exit}}' /proc/bus/input/devices)
```

- [ ] **Step 1:** Write both scripts; run `./build.sh --deploy`. Expected: pak on the SD card (`adb shell ls /mnt/SDCARD/Tools/tg5040/PocketJS.pak` lists 3 files).
- [ ] **Step 2:** Resolver check on the device: `adb shell` the awk line. Expected: `/dev/input/event3`.
- [ ] **Step 3 (Review Focus 5):** `adb shell 'cd /mnt/SDCARD/Tools/tg5040/PocketJS.pak && ./pocket-trimui-brick --check --package app.pkb'` prints `package admitted`. Then `./pocket-trimui-brick --check --package missing.pkb; echo exit=$?` prints a `pocket-trimui-brick:` error and `exit=1`.
- [ ] **Step 4:** Ask the user to open Tools → PocketJS. While it runs, capture the screen with `/home/vuk/Projects/trimui-brick/screen/fbcast` (headless receiver, as in NOTES) and view one frame as PNG. Expected (Review Focus 3): the hello app is visible, not NextUI.
- [ ] **Step 5:** Ask the user to press each button. Expected: matching label highlights. A captured frame shows at least one highlight. Then the user presses Menu. Expected (Review Focus 4): back in NextUI. `log.txt` ends with `completed N logical ticks; 1024x768; trimui-brick`.
- [ ] **Step 6:** Measure and record in `NOTES.md`: time from launch to first frame (user stopwatch or log timestamps), tick rate held (from `log.txt` ticks vs runtime), CPU use of the process (`/proc/<pid>/stat` over 5 s), any tearing seen. Add a dated log entry.
