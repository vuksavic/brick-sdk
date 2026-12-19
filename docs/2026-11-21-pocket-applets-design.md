# Pocket Applets on the TrimUI Brick: Hacker News and GitHub

Status: approved by the user (2026-11-21: "go ahead with hn and github"). Facts: `../NOTES.md`
("Pocket Nexus family: recon").

## Intent

Run Pocket Nexus's applets on the Brick, as far as the Brick can host them: **Hacker News and
GitHub**. The other twelve need the 3DS's touch screen, a camera, a file store, or companion
services that only Pocket Hub on a Mac answers.

## Goals

- Tools → Hacker News and Tools → GitHub start the official applets (unchanged sources) on the
  Brick, browse with buttons, fetch over Wi-Fi, quit with Menu.
- The applets' 480x272 full-screen layout shows at 2x (960x544), centred, black borders.
- HTTPS with certificate verification; each applet reaches only the hosts it declares.

## Non-goals

X, YouTube, Discord (companion services), touch/dual-screen applets, Pocket Shell's launcher,
Pocket Hub, the store, `--cpu` for applets, upstreaming.

## Approaches (for the 480x272 layout)

1. **A second Brick host contract with a 960x544 panel, letterboxed by the program (picked).** The
   resolver's `native` rule holds (480x272 at density 2 fills 960x544); the applets stay as written.
2. Patch the applets' full-screen viewport to 512x384: edits other people's layouts. Rejected.
3. Integer-fit/fit presentation: the applets ask for `native`. Rejected.

## Design

- `programs/trimui-brick/applet/pocket.host.json` (+ `pocket.host.config.ts`): id
  `trimui-brick-applet`, panel `[960, 544]`, logical `[[480, 272]]`, density 2, native,
  capabilities `input.buttons`, `text.glyphs.baked`, `audio.pcm`, `net.http`, `runtime.worker`.
  The same crate is built a second time with this profile (its own target dir and binary).
- `sdl.rs`: the window takes the display's own mode (1024x768); the GLES target's viewport is
  the panel centred in it; when they differ, `acquire` clears the whole window to black first
  (pocket-gles clears only the damaged region inside its viewport).
- `net.rs`: `Https`, the `pocket_linux_worker::Exchange`: `admits` = `https://` and a host from
  `--allow-host`; `start` runs the request on its own thread with `ureq` (rustls + webpki-roots,
  since the Brick has no CA bundle and its curl/OpenSSL is from 2017) and answers the call.
- `main.rs`: the guest wrapper also owns a `WorkerDomain` (start after the UI realm initializes,
  latch before each frame, stop before shutdown); `--allow-host H` (repeatable).
- Applets build (local only): the applets' Pocket Shell compiles against our local PocketJS
  `main`; a `trimui-brick` device in `applets/tools/build.ts`; each `.pocket` variant is written
  to a `.pkb`; `pocket/build-applets.sh` makes `Hacker News.pak` and `GitHub.pak` (binary,
  `app.pkb`, `hosts.txt` from `applet.hosts`, `launch.sh`).

## Risks

- `ureq`/`ring` cross-compiling with zig. GitHub without its companions: no avatars, maybe
  missing glyphs. Unauthenticated GitHub API rate limit (60 requests/hour).
