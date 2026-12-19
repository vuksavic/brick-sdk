# PocketJS on the TrimUI Brick, step 3: audio through SDL2

Status: approach picked by the user (2026-11-21: "beeps, go"). Facts: `../NOTES.md`.

## Intent

PocketJS apps on the Brick get sound. The framework already defines the sound API: the
`audio.pcm` capability (`contracts/spec/audio.ts`, `globalThis.audio`, credit-based s16 PCM
streams; `createWavPlayer` in `@pocketjs/framework/audio`). The Rust runtime our program uses
mounts only `ui`, so the program mounts `audio` itself and plays it through SDL2 audio.

## Goals

- `audio.pcm` playback ops on the Brick: `createStream`, `destroyStream`, `writePcm`, `play`,
  `pause`, `stop`, `setVolume`, `endStream`, `poll`, with the contract's limits (rates
  44100/22050/11025, 1-2 channels, 4 streams, 16384-frame rings) and events (`credit`,
  `underrun`, `ended`).
- The hello app beeps: each button press plays a short tone (pitch per button) through
  `createWavPlayer().loadPcm()`, and shows its underrun count.
- Works in both display modes (GPU default and `--cpu`).

## Non-goals

`audio.capture` (microphone), upstreaming, the music app (needs a 480x272 viewport).

## Approaches

1. **Mixer behind a mutex, SDL audio callback pulls (picked).** The device clock drives
   consumption, as the contract's frame rules describe, so sound keeps playing through a late
   tick. The main thread and the callback share one `Mutex<Mixer>`; each holds it for a copy.
2. `SDL_QueueAudio` from the main loop each tick: single-threaded, but a late tick or clock
   drift between the tick timer and the codec is an audible gap. Rejected.
3. ALSA directly (`platforms/linux/alsa`): user asked for SDL; SDL already resamples to the
   codec rate. Rejected.

## Design

- `programs/trimui-brick/src/audio.rs`:
  - `Mixer`: 4 slots; handle = `generation << 3 | slot` (PSP's scheme, stale handles ignored);
    per-stream stereo ring at the source rate (mono duplicated at write); integer upsample to
    44.1 kHz (factor 1/2/4) with linear interpolation; volume; i32 mix clamped to s16.
    Underrun is edge-triggered per starved episode; after `endStream` and a drained ring the
    stream auto-pauses and reports `ended`. `poll()` diffs state per slot in slot order:
    ended, underrun, then `credit` when free frames changed since the last credit.
  - Binding: `mount(ctx, Arc<Mutex<Mixer>>)` sets `globalThis.audio` with the nine ops
    (`writePcm` copies from the borrowed ArrayBuffer before returning).
  - SDL device: `SDL_InitSubSystem(AUDIO)`, `SDL_OpenAudioDevice` 44100 Hz s16 stereo,
    1024-frame buffer, callback locks the mixer and mixes; Drop closes the device, then quits
    the subsystem.
- `main.rs`: a `Guest` wrapper around `RquickjsGuest` that mounts `audio` after the inner
  initialize; delegates everything else. Audio opens in both display modes; if SDL audio fails,
  the program logs `audio: unavailable: <SDL error>` and does not mount `audio` (apps degrade to
  silence, as the contract allows). `--headless` and `--check` never open audio.
- Host contract: `audio.pcm` added to `pocket.host.json` capabilities and
  `TRIMUI_BRICK_CAPABILITIES`; hello declares the feature.

## Risks

- The Brick's codec rate may not be 44.1 kHz: SDL converts (allowed_changes 0).
- ALSA latency/underruns under the 1024-frame buffer: measured by the app's underrun count.
