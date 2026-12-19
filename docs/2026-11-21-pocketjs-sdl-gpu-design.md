# PocketJS on the TrimUI Brick, step 2: GPU rendering through SDL2

Status: approved by the user (2026-11-21). Facts: `../NOTES.md` ("GPU step recon").

## Intent

Step 1 runs PocketJS on the Brick with the CPU rasterizer on fbdev at ~21 fps and 100% of one
core. Render with PocketJS's existing GLES2 renderer (`pocket-gles2`) instead, using SDL2 for
the window, the GL context and the buffer swap. SDL2 is proven on the device (`mali` video
driver, `opengles2`).

## Goals

- The hello app renders through `pocket-gles2` on the Brick at about 60 fps.
- CPU use measured against step 1 (100% of one core).
- All buttons, Menu quit and the Menu+Vol rule keep working.
- Laptop tests stay green.

## Non-goals

Audio (a candidate next step via SDL audio), sleep/power, partial refresh on the CPU path,
upstreaming.

## Approaches

1. **SDL2 for window + GL context + swap; input stays on evdev.** Picked (user approved
   "build the GPU step on SDL2"; keeping evdev is my call). SDL already works on this
   device and handles PowerVR's EGL setup; evdev input, the keymap and Menu+Vol are proven and tested.
2. EGL directly against PowerVR's `NULL_WSEGL` (rg-ds-plus style). Rejected: re-does what SDL
   already gets right on this device.
3. SDL for input too (GameController API). Rejected for now: replaces proven code for no gain.

## Design

- `programs/trimui-brick/src/sdl.rs`: minimal SDL2 FFI. Opens a 1024x768
  `SDL_WINDOW_FULLSCREEN | SDL_WINDOW_OPENGL` window with a GLES 2.0 context. Implements
  `pocket_gles::ContextAccess` (make the SDL context current; one target), a renderer wrapper
  around `pocket_gles2::Renderer`, and a `DisplayOutput` whose `flush` calls `SDL_GL_SwapWindow`.
  Vsync is requested (`SDL_GL_SetSwapInterval(1)`); whether PowerVR honours it is measured.
- `main.rs`: GPU path by default; `--cpu` keeps step 1's fbdev path for A/B comparison;
  `--headless` unchanged.
- Linking: the program links `SDL2` and `GLESv2` (pocket-gles calls `gl*` as plain extern
  symbols). For the cross build, `build.sh` pulls `/usr/trimui/lib/libSDL2-2.0.so.0` and
  `/usr/lib/libGLESv2.so` from the Brick into `.pocket-build/trimui-brick/libs`, and `build.rs`
  adds that directory to the link search path (env `POCKETJS_TRIMUI_BRICK_LIBS`), like
  rg-ds-plus does for libmali. At runtime the pak uses the device's own copies;
  `launch.sh` exports `LD_LIBRARY_PATH=/usr/trimui/lib`.

## Risks

- PowerVR may ignore the swap interval: then pacing comes from the runtime's 60 Hz schedule
  (possible tearing).
- Linker strictness about the GL library's own dependencies (`libIMGegl.so` etc.) when
  linking against the pulled `.so` files.
