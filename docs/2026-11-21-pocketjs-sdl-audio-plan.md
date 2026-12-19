# PocketJS Audio on the Brick via SDL2 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans. Steps use checkbox (`- [ ]`) syntax.

**Goal:** `globalThis.audio` (`audio.pcm` playback) on the Brick through SDL2 audio; the hello app beeps per button.

**Architecture:** A pure `Mixer` (slots, rings, upsample, events) behind `Arc<Mutex<_>>`, pulled by an SDL audio callback and driven by JS ops mounted by a `Guest` wrapper around `RquickjsGuest`.

**Tech Stack:** Rust, raw SDL2 FFI, rquickjs 0.14 (same as `pocket-guest-rquickjs`), Solid app.

**Spec:** `/home/vuk/Projects/trimui-brick/docs/2026-11-21-pocketjs-sdl-audio-design.md`; contract `pocketjs/contracts/spec/audio.ts`; reference `pocketjs/platforms/psp/audio/src/streams.rs`.

## Global Constraints

- Branch `trimui-audio` from `trimui-gpu` (2b98c79; GPU work is not merged). Change only `programs/trimui-brick/**` and `Cargo.lock`.
- Contract values from `pocket_spec::audio`: `RATES = [44100, 22050, 11025]`, `MAX_CHANNELS = 2`, `RING_FRAMES = 16384`, `MAX_STREAMS = 4`. Events are JSON: `{"t":"credit","h":H,"free":N}`, `{"t":"underrun","h":H}`, `{"t":"ended","h":H}`.
- Handles: `generation << 3 | slot`; unknown handle: `writePcm` returns 0, other ops do nothing.
- SDL2 ABI: `SDL_INIT_AUDIO = 0x10`, `AUDIO_S16LSB = 0x8010`; `SDL_AudioSpec` = `{freq:i32, format:u16, channels:u8, silence:u8, samples:u16, padding:u16, size:u32, callback, userdata}`.
- Test command: `POCKETJS_PROFILE_RS=$PWD/.pocket-build/trimui-brick/profile/pocket_profile.rs cargo test -p pocket-trimui-brick` (the profile must be re-exported after the contract change: `pocket/build.sh` does it).

## Review Focus

1. **Audio device missing or busy** (no ALSA card, another app holds it): app must still run, silent, with `audio: unavailable: …` in the log. Task 2 smoke runs with `SDL_AUDIODRIVER=bogus`.
2. **Stale handle after destroy** (player reloads per beep): ops on an old handle must not touch the new stream. Task 1 test.
3. **Mutex poisoning / panic in the callback**: a poisoned lock must output silence, not abort. Task 1: `mix` is infallible over plain slices; the callback treats a poisoned lock as silence.
4. **Shutdown while the callback runs**: Menu quit exits 0. Task 3 checks `exit=0`.
5. **Guest reinitialize** (runtime re-initializes the guest): `audio` must be mounted again on the new context. The wrapper mounts on every `initialize`.

---

### Task 1: `Mixer` core

**Files:** Create `programs/trimui-brick/src/audio.rs` (Mixer + tests); modify `main.rs` (`mod audio;`).

**Interfaces (produces):** `pub struct Mixer` with `new()`, `create_stream(rate: u32, channels: u32) -> i32`, `destroy_stream(h)`, `write_pcm_le(h, bytes: &[u8]) -> i32`, `play(h)`, `pause(h)`, `stop(h)`, `set_volume(h, f64)`, `end_stream(h)`, `poll() -> Option<String>`, `mix(out: &mut [i16])` (interleaved stereo at 44100).

- [ ] **Step 1:** `git switch -c trimui-audio`. Tests in `audio.rs`:
  - `create_stream_accepts_contract_formats_only`: 22050/1 ≥ 0; 48000/2 = -1; 44100/3 = -1; a fifth live stream = -1.
  - `write_accepts_up_to_ring_space_and_credit_reports_it`: write 20000 mono frames → returns 16384; `poll()` = credit free 0 (after a first credit reflecting the change).
  - `upsampled_stream_consumes_half_rate_and_scales_volume`: 22050 mono, write 1024 frames of 10000, play, volume 0.5, mix 1024 output frames → output samples ≈ 5000 (after the first interpolated frame), ring holds 512 frames (credit free = 16384 - 512).
  - `underrun_is_reported_once_per_starved_episode`: play an empty stream, mix twice → exactly one underrun event; write + mix + starve again → a second one.
  - `ended_after_end_stream_and_drain_auto_pauses`: write 100 frames, play, endStream, mix 1024 → `ended` event, then further writes + mix produce no output until `play`.
  - `stale_handle_is_ignored_after_destroy`: create h1, destroy, create h2 (same slot) → `write_pcm_le(h1, …) == 0`, h2 unaffected.
- [ ] **Step 2:** run tests → compile FAIL (`Mixer` missing).
- [ ] **Step 3:** implement `Mixer` per the design.
- [ ] **Step 4:** tests pass (7 old + 6 new = 13); clippy clean for the crate.
- [ ] **Step 5:** commit `feat(trimui-brick): audio.pcm stream mixer`.

### Task 2: binding, SDL device, guest wrapper, contract, beeps

**Files:** modify `audio.rs` (binding `mount`, `Device`), `main.rs` (wrapper, wiring), `Cargo.toml` (`rquickjs = { version = "0.14", default-features = false }`), `pocket.host.json` + `pocket.host.config.ts` (`audio.pcm`), `hello/pocket.host.config.ts` (feature), `hello/app.tsx` (beeps).

**Interfaces:** `pub fn mount(ctx: &rquickjs::Ctx, mixer: Arc<Mutex<Mixer>>) -> rquickjs::Result<()>`; `pub fn open(mixer: Arc<Mutex<Mixer>>) -> io::Result<Device>` (prints `audio: SDL <driver> <freq> Hz <ch> ch`); `struct AudioGuest { inner: RquickjsGuest, mixer: Option<Arc<Mutex<Mixer>>> }` implements `pocket_runtime::guest::Guest` by delegation, mounting after `initialize`.

- [ ] **Step 1:** test `js_ops_drive_the_mixer` on a bare rquickjs `Runtime`/`Context`: `mount`, eval `const h=audio.createStream(22050,1); audio.writePcm(h,new Int16Array(64).buffer)` → 64; `audio.poll()` is a credit string for `h`; `typeof audio.endStream === "function"`.
- [ ] **Step 2:** run → FAIL (`mount` missing). **Step 3:** implement binding + `Device` + wrapper + wiring (audio opened in GPU and `--cpu` modes after the display; failure logs `audio: unavailable: <err>` and leaves `audio` unmounted). **Step 4:** tests pass (14); clippy clean.
- [ ] **Step 5:** contract + app: add `audio.pcm` to host json and `TRIMUI_BRICK_CAPABILITIES`; hello features add `audio.pcm`; app: one `createWavPlayer()`, on each press edge `loadPcm(tone(freq))` + `play()`, `pump()` every frame; 12 pitches (one per label, a C-major run from C5), 120 ms at 22050 Hz mono with a 5 ms fade in/out; a line `underruns: N`.
- [ ] **Step 6:** `pocket/build.sh` (re-export, admission, cross build). Laptop smoke: `SDL_VIDEODRIVER=offscreen … --frames 120 --input /dev/input/event3` → log has `audio: SDL`, exit 0; `SDL_AUDIODRIVER=bogus … --frames 30` → `audio: unavailable:`, exit 0.
- [ ] **Step 7:** commit `feat(trimui-brick): play audio.pcm streams through SDL2 audio`.

### Task 3: on the Brick

- [ ] **Step 1:** `pocket/build.sh --deploy`; `--check` over adb → `package admitted`.
- [ ] **Step 2:** user launches Tools → PocketJS, presses every button, holds none at the end, Menu quits. Expected: a distinct beep per button, `underruns: 0` on screen (fbcast capture), log `audio: SDL alsa …`, `exit=0`. Then once with `--cpu` in `args.txt`: beeps too.
- [ ] **Step 3:** NOTES.md: audio section + dated log line. `args.txt` left empty.
