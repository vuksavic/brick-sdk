# MicroTS on the Brick Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans.

**Goal:** `apps/solid-aot-lab`, compiled to Rust by MicroTS, runs on the Brick with no JavaScript engine (Tools → MicroTS Lab).

**Architecture:** `pocket compile --aot` against the `trimui-brick-applet` host contract (480x272 @2) writes the app's Rust, styles and baked fonts; pocket-trimui-brick's `aot` feature links them through `microts::runtime::AotGuest` and boots with `Runtime::boot_aot_deferred`. Display, GPU renderer, input and pacing are the existing ones.

**Spec:** approved by the user ("move on to microts", after the recon in NOTES.md "Pocket Nexus family"). Branch `brick-microts` from `brick-applets` (3bd4534).

## Review Focus

1. A tick-rate or viewport mismatch between the generated app and the profile: boot must fail with an error, not a panic. `aot::boot` returns the runtime's error.
2. `--check`/`--package` in an AOT build: ignored, help says the app is built in.

### Task 1: `aot` feature
- [ ] Test `the_compiled_app_boots_and_ticks_headless` (feature `aot`): `run(--headless --frames 30)` is Ok. RED: no `aot` module.
- [ ] `Cargo.toml` feature `aot = ["dep:microts"]`; `build.rs` passes `TRIMUI_BRICK_AOT_GENERATED`; `src/aot.rs` (BrickHost, `impl AotApp for Box<App>`, `boot`); `main.rs` skips the package in AOT builds.
- [ ] Tests: default features 21 pass; `--features aot` with the applet profile pass. Commit.
### Task 2: device
- [ ] `pocket/build-microts.sh [--deploy]` → `Tools/tg5040/MicroTS Lab.pak`; user runs it; capture; CPU vs JS; NOTES.
