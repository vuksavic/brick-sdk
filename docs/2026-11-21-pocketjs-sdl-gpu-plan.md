# PocketJS GPU Rendering on the Brick via SDL2 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `pocket-trimui-brick` renders through PocketJS's GLES2 renderer in an SDL2 window on the Brick, at about 60 fps, with step 1's CPU path kept behind `--cpu`.

**Architecture:** A new `src/sdl.rs` in `programs/trimui-brick` opens a fullscreen GLES 2.0 SDL window and adapts it to `pocket_gles2::Renderer` (`ContextAccess`) and to `DisplayOutput` (flush = `SDL_GL_SwapWindow`), following `programs/rg-ds-plus/src/gpu.rs` without its GBM/KMS half. Input stays on evdev. The program links `SDL2` and `GLESv2`; the cross build links against copies pulled from the Brick.

**Tech Stack:** Rust 1.98.1, raw SDL2 FFI (no `sdl2` crate), `pocket-gles` + `pocket-gles2`, cargo-zigbuild, adb.

**Spec:** `/home/vuk/Projects/trimui-brick/docs/2026-11-21-pocketjs-sdl-gpu-design.md`. Facts: `/home/vuk/Projects/trimui-brick/NOTES.md` ("GPU step recon", "Cross toolchain", "PocketJS running on the Brick").

## Global Constraints

- Repo `/home/vuk/Projects/trimui-brick/pocketjs`, branch `trimui-gpu` from `main` (0c87e51). Change only `programs/trimui-brick/**` and `Cargo.lock`.
- bun: `/home/vuk/Projects/trimui-brick/.tools/bun-1.4.2/bun-linux-x64/bun` (not the global bun). Build/deploy through `/home/vuk/Projects/trimui-brick/pocket/build.sh`.
- SDL2 ABI values (verified in the SDK headers): `SDL_INIT_VIDEO = 0x20`, `SDL_WINDOW_FULLSCREEN = 0x1`, `SDL_WINDOW_OPENGL = 0x2`, `SDL_WINDOWPOS_UNDEFINED = 0x1FFF0000`, `SDL_GL_CONTEXT_MAJOR_VERSION = 17`, `SDL_GL_CONTEXT_MINOR_VERSION = 18`, `SDL_GL_CONTEXT_PROFILE_MASK = 21`, `SDL_GL_CONTEXT_PROFILE_ES = 0x4`. Context: GLES 2.0.
- Device libs: `/usr/trimui/lib/libSDL2-2.0.so.0` (SONAME `libSDL2-2.0.so.0`), `/usr/lib/libGLESv2.so` (SONAME `libGLESv2.so.2`, `/usr/lib/libGLESv2.so.2` exists). Link names `SDL2`, `GLESv2`.
- Panel 1024x768, `PixelFormat::Rgba8888`, `DisplayRole::Primary`, `TargetOwnership::DeviceOwned`.
- **Pacing decision (refines the spec's "vsync is requested"):** default swap interval **0** with the existing `TickSchedule` pacing, as rg-ds-plus does (`eglSwapInterval(display, 0)`), because interval 1 plus the schedule can wait twice per frame. `--vsync` sets interval 1 so the device run measures both.

## Review Focus

1. **SDL/GL init failure** (no video driver, context refused): must exit 1 with SDL's error text, not hang. Task 1 runs a bogus `SDL_VIDEODRIVER` and checks exit 1 + message.
2. **Launched without `/usr/trimui/lib` on the library path** (adb run, other launcher): must still start. `launch.sh` exports it; Task 2 runs the pak through `launch.sh` over adb.
3. **Double pacing halving the frame rate:** default mode must hold ≥ 55 fps on the device. Task 2 measures every mode.
4. **Teardown order** (GL objects freed after the context is gone): Menu quit must still exit 0, with no crash. Task 1 checks a laptop run's exit code; Task 2 checks the device log for `exit=0`.
5. **Wrong colours or flipped image on the GPU path:** must look like the CPU path. Task 2 captures both modes and compares.

---

### Task 1: SDL2 GLES display in `programs/trimui-brick`

**Files:**
- Create: `programs/trimui-brick/src/sdl.rs`
- Modify: `programs/trimui-brick/src/main.rs` (`mod sdl;`, options, display selection)
- Modify: `programs/trimui-brick/Cargo.toml`: add, as in rg-ds-plus, `[target.'cfg(target_os = "linux")'.dependencies]` `pocket-gles` and `pocket-gles2` (`workspace = true, default-features = true`)
- Modify: `programs/trimui-brick/build.rs`: on target_os linux, `cargo:rustc-link-lib=dylib=SDL2` and `=GLESv2`; `cargo:rerun-if-env-changed=POCKETJS_TRIMUI_BRICK_LIBS`; if that env is set, `cargo:rustc-link-search=native=<it>`

**Interfaces:**
- Produces in `sdl.rs`:
  - `pub fn descriptor(size: [u32; 2]) -> DisplayDescriptor`: Primary, `size`, `Rgba8888`, stride `size[0] * 4`, `DeviceOwned`, `double_buffered = true`, `vsync = VsyncSource::Timer`.
  - `pub fn open(size: [u32; 2], vsync: bool) -> io::Result<(Renderer, Display)>`: `SDL_Init(VIDEO)`, GL attributes (ES 2.0), fullscreen OpenGL window of `size`, `SDL_GL_CreateContext`, `SDL_GL_SetSwapInterval(if vsync {1} else {0})`, `pocket_gles2::Renderer::new(Context)`, `register_target(TargetConfig::new((), size, Viewport::new(0, 0, size[0], size[1]), PixelFormat::Rgba8888))`. Every SDL failure returns `io::Error` carrying `SDL_GetError()`. Prints `display: SDL2 GLES2 (swap interval N)` to stderr.
  - `struct Context` (window + GL context) `impl pocket_gles::ContextAccess` with `NativeTarget = ()`: `ensure_current`/`bind_target` call `SDL_GL_MakeCurrent` when `SDL_GL_GetCurrentContext()` differs.
  - `pub struct Renderer` (`impl pocket_drivers::Renderer`, delegating like rg-ds-plus) and `pub struct Display` (`impl DisplayOutput`: `acquire` = full-panel `Target::DeviceOwned(driver.target(handle))`, `flush` = `SDL_GL_SwapWindow`, returns an incrementing `u64`; `wait` ok for the latest token; `vsync()` = `VsyncSource::Timer`). Both share `Rc<RefCell<pocket_gles2::Renderer<Context>>>` and an `Rc` to a struct whose `Drop` runs `SDL_GL_DeleteContext`, `SDL_DestroyWindow`, `SDL_Quit`. Field order: driver before that struct (GL objects die while the context lives), as rg-ds-plus documents.
- Produces in `main.rs`: `fn parse_options(args: impl IntoIterator<Item = String>) -> Result<Option<Options>, Box<dyn Error>>` (today's `options()` body over the given args); `Options` gains `cpu: bool`, `vsync: bool` (`--cpu`, `--vsync`). Non-headless: `--cpu` → step 1 fbdev path unchanged; else `sdl::open(size, options.vsync)` → `add_renderer` + `add_display` (via the existing `register` size check). Evdev input unchanged in both modes. Help text lists `--cpu` and `--vsync`.
- `mod sdl` is `#[cfg(target_os = "linux")]` (it uses the linux-only gles deps). The tests below need `use pocket_drivers::{DisplayRole, PixelFormat, TargetOwnership};` in the test module.

- [ ] **Step 1:** `git switch -c trimui-gpu`. Write failing tests in `main.rs`'s test module:

```rust
#[test]
fn gpu_is_default_and_flags_select_cpu_or_vsync() {
    let o = parse_options(Vec::<String>::new()).unwrap().unwrap();
    assert!(!o.cpu && !o.vsync);
    let o = parse_options(["--cpu".to_string()]).unwrap().unwrap();
    assert!(o.cpu);
    let o = parse_options(["--vsync".to_string()]).unwrap().unwrap();
    assert!(o.vsync);
}
#[test]
fn sdl_display_is_a_device_owned_rgba_primary_panel() {
    let d = sdl::descriptor([1024, 768]);
    assert_eq!((d.width, d.height, d.stride_bytes), (1024, 768, 4096));
    assert_eq!(d.format, PixelFormat::Rgba8888);
    assert_eq!(d.target_ownership, TargetOwnership::DeviceOwned);
    assert_eq!(d.role, DisplayRole::Primary);
    assert!(d.double_buffered);
}
```
- [ ] **Step 2:** `POCKETJS_PROFILE_RS=$PWD/.pocket-build/trimui-brick/profile/pocket_profile.rs cargo test -p pocket-trimui-brick`. Expected: compile FAIL (`parse_options`, `sdl` missing).
- [ ] **Step 3:** Implement the Interfaces above (Cargo.toml, build.rs, sdl.rs, main.rs).
- [ ] **Step 4:** Re-run Step 2. Expected: 7 tests pass. `cargo clippy -p pocket-trimui-brick --all-targets` shows no warning in this crate.
- [ ] **Step 5 (Review Focus 1, 4) laptop smoke:** build host debug (`--target-dir .pocket-build/trimui-brick/host`), then
  `SDL_VIDEODRIVER=offscreen .../pocket-trimui-brick --frames 30 --package .pocket-build/trimui-brick/app.pkb; echo exit=$?`. Expected: `display: SDL2 GLES2 (swap interval 0)`, `completed 30 logical ticks; 1024x768; trimui-brick`, `exit=0`. Then `SDL_VIDEODRIVER=bogus ... --frames 1; echo exit=$?`. Expected: `pocket-trimui-brick: ` + an SDL error, `exit=1`. If `offscreen` cannot give a GLES context on the laptop, rule in the ledger and run the smoke on the device in Task 2 instead.
- [ ] **Step 6:** Commit: `git add Cargo.lock programs/trimui-brick && git commit -m "feat(trimui-brick): render with GLES2 through an SDL2 window"`

### Task 2: Cross-link, deploy, measure on the Brick

**Files:**
- Modify: `/home/vuk/Projects/trimui-brick/pocket/build.sh`: before the cross build, if `$OUT/libs/libGLESv2.so` is missing, `adb pull /usr/trimui/lib/libSDL2-2.0.so.0` and `/usr/lib/libGLESv2.so` into `$OUT/libs`, `ln -sf libSDL2-2.0.so.0 $OUT/libs/libSDL2.so`; export `POCKETJS_TRIMUI_BRICK_LIBS=$OUT/libs` for the zigbuild. The host build is unchanged (links the laptop's own SDL2/GLESv2).
- Modify: `/home/vuk/Projects/trimui-brick/pocket/launch.sh`: `export LD_LIBRARY_PATH=/usr/trimui/lib:$LD_LIBRARY_PATH`; append the contents of `args.txt` beside it (if present) to the program's arguments, so modes can be switched over adb without a rebuild.
- Modify: `/home/vuk/Projects/trimui-brick/NOTES.md`

**Interfaces:**
- Consumes: Task 1's binary, `--cpu`, `--vsync`, `display: SDL2 GLES2 (swap interval N)` log line.

- [ ] **Step 1:** `./build.sh --deploy`. Expected: cross link succeeds (if the linker rejects the GL library's own unresolved deps such as `libIMGegl.so`, rule: add `-C link-arg=-Wl,--allow-shlib-undefined` for the aarch64 target only, ledger it); `aarch64` ELF; 3 files pushed.
- [ ] **Step 2 (Review Focus 2):** over adb with the user in NextUI's menu: `adb shell 'cd /mnt/SDCARD/Tools/tg5040/PocketJS.pak && ./pocket-trimui-brick --check --package app.pkb'` → `package admitted`.
- [ ] **Step 3 (Review Focus 3, 4, 5):** for each mode (`args.txt` empty, `--vsync`, `--cpu`; written via `adb shell`): the user launches Tools → PocketJS, holds one button, waits ~20 s, presses Menu. During the run, sample CPU use (`/proc/<pid>/stat`, 5 s) and capture one frame with `screen/fbcast` (headless receiver, as in NOTES). After quit, read `log.txt`: compute frames/s from `completed N logical ticks` over `end - start`; expect `exit=0`. Expected: default mode ≥ 55 fps; GPU frames match the CPU frame's layout and colours (held button highlighted in both). In the default-mode run, the user also does Menu+Vol once before quitting: brightness changes, app stays.
- [ ] **Step 4:** Record in `NOTES.md` (PocketJS section + dated log line): fps and CPU per mode, whether `--vsync` changed fps/tearing, link quirks met. Leave `args.txt` empty on the device.
