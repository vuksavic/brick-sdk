# Pocket Applets (HN, GitHub) on the Brick Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans. Steps use checkbox (`- [ ]`) syntax.

**Goal:** Tools → Hacker News and Tools → GitHub run the official applets on the Brick.

**Architecture:** Same program, second host contract (960x544 panel, letterboxed); a worker domain with an HTTPS `Exchange`; applets compiled by their own Pocket Shell CLI against our PocketJS and unpacked to `.pkb`.

**Tech Stack:** Rust (ureq 2 + rustls), pocket-linux-worker, SDL2 GLES2, bun 1.4.2, Pocket Shell CLI.

**Spec:** `/home/vuk/Projects/trimui-brick/docs/2026-11-21-pocket-applets-design.md`

## Global Constraints

- pocketjs: branch `brick-applets` from `main` (326832c). applets: local branch `brick` (no push).
- Letterbox for window 1024x768, panel 960x544: viewport x=32, y=112, 960x544.
- `admits`: scheme `https`, host (lower case, port absent or 443) in the allow list; everything else (incl. `companion.pocket`) refused.
- Test command: `POCKETJS_PROFILE_RS=$PWD/.pocket-build/trimui-brick/profile/pocket_profile.rs cargo test -p pocket-trimui-brick`.

## Review Focus

1. **No Wi-Fi / DNS failure**: the applet shows its own error state; no crash, Menu quits (exit 0). Task 3 device run with Wi-Fi as is; `fetch` maps transport errors to `Failure`.
2. **Response larger than the request's `max_bytes`**: refused as a `Failure`, not truncated silently. Task 2 test.
3. **A redirect or a host outside the list** (GitHub avatars redirect; `companion.pocket`): not followed off-list. Task 2: ureq redirects off (`redirects(0)`); `admits` test.
4. **Borders keep stale pixels** (NextUI's last frame): cleared to black every frame. Task 1 capture on device.
5. **Worker fault** (bad worker JS, panic): program exits 1 with the worker's message, not a hang. `WorkerDomain::latch` error propagates as a guest error.

---

### Task 1: letterbox + applet host contract

**Files:** `programs/trimui-brick/src/sdl.rs`, `main.rs` (test), new `programs/trimui-brick/applet/pocket.host.json`, `applet/pocket.host.config.ts`.

**Interfaces:** `pub fn letterbox(window: [u32; 2], panel: [u32; 2]) -> pocket_gles::Viewport` (centred; panel larger than window → `(0,0,window)`); `sdl::open(panel, vsync)` unchanged signature, window from `SDL_GetDesktopDisplayMode(0)`.

- [ ] Step 1: `git switch -c brick-applets`; test `letterbox_centres_the_panel_in_the_window`: `letterbox([1024,768],[960,544])` = `Viewport::new(32,112,960,544)`; `letterbox([1024,768],[1024,768])` = `Viewport::new(0,0,1024,768)`.
- [ ] Step 2: run → FAIL (`letterbox` missing). Step 3: implement letterbox, display-mode window, full-window clear in `acquire` when letterboxed. Step 4: tests pass (16); clippy clean.
- [ ] Step 5: applet host contract files; `pocket host export --config programs/trimui-brick/applet/pocket.host.config.ts` succeeds.
- [ ] Step 6: commit `feat(trimui-brick): letterbox a smaller panel; applet host contract`.

### Task 2: HTTPS exchange + worker domain

**Files:** new `programs/trimui-brick/src/net.rs`; `main.rs` (guest wrapper, `--allow-host`); `Cargo.toml` (`pocket-linux-worker`, `ureq = { version = "2", default-features = false, features = ["tls"] }`).

**Interfaces:** `pub fn admitted(hosts: &[String], url: &str) -> bool`; `fn fetch(agent: &ureq::Agent, request: &Request) -> Result<Response, Failure>`; `pub struct Https` (impl `Exchange`).

- [ ] Step 1: tests: `only_https_to_listed_hosts_is_admitted` (`https://hacker-news.firebaseio.com/v0/x` yes; `http://…` no; `https://companion.pocket/images/x` no; `https://HACKER-NEWS.firebaseio.com:443/` yes; `https://evil.com/?h=hacker-news.firebaseio.com` no); `fetch_returns_status_headers_and_body` (local `TcpListener` answers `404` with `X-Test: a` and `nope!` → status 404, header `x-test`=`a`, body `nope!`); `fetch_refuses_a_body_over_max_bytes` (10-byte body, `max_bytes` 4 → `Failure { reached: true, .. }`); `parse_options` accepts `--allow-host`.
- [ ] Step 2: run → FAIL. Step 3: implement. Step 4: tests pass (20); clippy clean. Laptop: hello app still runs headless/offscreen (exit 0).
- [ ] Step 5: commit `feat(trimui-brick): applet workers fetch over HTTPS`.

### Task 3: build the applets, deploy, try them

**Files:** `applets/tools/build.ts` (device `trimui-brick`), applets' `vendor/pocket-shell/vendor/pocketjs` checked out at our `main`, new `pocket/build-applets.sh`, `pocket/launch.sh` (`hosts.txt` → `--allow-host`), NOTES.md.

- [ ] Step 1: `bun run setup` in applets; `bun tools/build.ts trimui-brick --apps hn,github` → two `.pocket` packages admitted by the Brick applet contract.
- [ ] Step 2: `.pocket` → `.pkb` (Pocket Shell `runtime/package/bundle.ts`); host `--check` admits both.
- [ ] Step 3: `build-applets.sh --deploy`: profile export, cross build with the applet profile, paks `Hacker News.pak`, `GitHub.pak`.
- [ ] Step 4: user runs both: lists load, navigation works, Menu quits; capture shows centred 960x544 with black borders; log `exit=0`.
- [ ] Step 5: NOTES + commits (pocketjs branch; applets local branch).
