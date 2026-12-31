# Terminal Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.
> Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `Terminal.pak`, a terminal for the Brick typed with D9, with `ssh`, `tmux`, `btop` and `pfetch`.

**Architecture:** One SDL2 program around `libvterm`. Headers hold the logic and are tested on the laptop, `main.c` draws.
The bundled programs are built or fetched by `deps.sh`, the fonts by `fonts.sh`.

**Tech Stack:** C (gcc 8.3, glibc 2.33 on the Brick), SDL2, SDL2_ttf, libvterm 0.3.3, OpenSSH 10.7p2, OpenSSL 3.5.10,
tmux 3.8b, libevent 2.1.13, ncurses 6.6, btop 1.4.8, pfetch-rs 3.1.1.

**Spec:** `docs/2026-12-31-terminal-design.md`

## Global Constraints

- Screen 1024x768. Neutral grays from `screen.h` for the app's own parts. Programs' colours as sent.
- `d9/sdl/d9.h` stays as it is.
- Apple fonts and private keys never enter the repository. Downloads have a fixed version and a SHA-256.
- Nothing is installed into the Brick's system. Keys only in `/root/.ssh`, 700 and 600.
- Commits: Conventional Commits, lower case, no contributor lines.

## Review Focus

1. Output without end (`yes`): buttons still work and Ctrl+C stops it.
2. A key file with a hostile or taken name, a broken key, or a full disk: nothing is overwritten, the original stays.
3. A button held while Start goes up or down: no stray character.
4. A font change while a full-screen program runs: it gets the new size, and nothing is read outside the grid.
5. The shell or `ssh` ends while the menu is open.

## Tasks

### Task 1: Programs and fonts

**Files:** `terminal/deps.sh`, `terminal/fonts.sh`, `terminal/pixels.py`, `terminal/Makefile`, `.gitignore`
**Produces:** `deps/{host,brick}/lib/libvterm.a` and `include/`; `deps/brick/bin/{ssh,scp,sftp,ssh-keygen,ssh-agent,ssh-add,tmux,btop,pfetch}`,
`deps/brick/share/{terminfo,locale/C.UTF-8}`; `ttf/*.ttf`.

- [ ] `deps.sh fetch|host|brick`, tarballs checked against SHA-256 values in the script. Static libraries, dynamic libc.
  OpenSSH: `--sysconfdir=/mnt/SDCARD/Tools/tg5040/Terminal.pak/etc`.
- [ ] `fonts.sh`: downloads, checks, converts to TTF. `pixels.py` makes a TTF of square pixels from a BDF.
- [ ] Check: every program answers its version option on the Brick; `tmux` starts a session there.
- [ ] Check: Monaco 9, ProFont 9 and GohuFont 8 drawn at 2x have only whole 2x2 pixels.
- [ ] Commit `feat(terminal): get the programs and fonts`

### Task 2: `term.h`, the shell in a grid

**Produces:** `term_open(term *, int rows, int cols, char *const argv[])`, `term_read(term *, unsigned budget_ms)` (1 when something
changed), `term_send(term *, const key_event *)`, `term_resize(term *, int rows, int cols)`,
`term_cell(term *, int row, int col, int back, VTermScreenCell *)` (`back` lines scrolled up), `term_secret(term *)`, `term_close(term *)`;
fields `rows, cols, cursor, cursor_on, full` (a full-screen program), `back_count, ended, status`.

- [ ] Failing tests with a real `/bin/sh`: text and colour arrive; UTF-8; 2,000 lines kept and the oldest dropped; resize reaches
  the program (`stty size`); arrows change in application mode; `term_secret` during `stty -echo`; exit code; `yes` keeps within the budget.
- [ ] Implement, tests pass, commit `feat(terminal): run a shell in a grid`

### Task 3: `keys.h`, buttons to keys

**Produces:** `key_event {int key; char c; int alt;}`, `enum {KEY_CHAR, KEY_ENTER, KEY_ESC, KEY_TAB, KEY_BACKSPACE, KEY_UP, KEY_DOWN, KEY_LEFT,
KEY_RIGHT, KEY_PGUP, KEY_PGDN, KEY_HOME, KEY_END}`, `keys_init(keys *, int multi)`, `keys_step(keys *, unsigned buttons, int start_tapped, unsigned now,
key_event out[KEYS_MAX])` returning how many; fields `pad` (the `d9`), `shown`, `ctrl`, `alt`.

- [ ] Failing tests, one per row of the design's button table in both modes, plus: multi-tap letters once; delete before and after
  sending; Ctrl+C is byte 3, Alt+x is ESC x; Start released while A is held types nothing; repeats at 400 and 45 ms.
- [ ] Implement, tests pass, commit `feat(terminal): turn d9 and the buttons into keys`

### Task 4: `glyphs.h`, fonts

**Consumes:** `ttf/`. **Produces:** `FONTS[]`, `glyphs_open(int font, int size)` setting `cell_w, cell_h`, `glyph_draw(uint32_t c, int x, int y, SDL_Color, int bold)`,
`shape(uint32_t c, int w, int h, SDL_Rect out[])` for lines, blocks and braille.

- [ ] Failing tests for `shape`: `─` spans the cell, `│` too, `┼` joins them, `█` is the cell, `⣿` has 8 dots inside it, neighbours meet at every cell size.
- [ ] Implement, tests pass, commit `feat(terminal): draw characters in ten fonts`

### Task 5: `sshkeys.h`, keys

**Produces:** `key_list(const char *dir, ssh_key[], int max)`, `key_waiting(const char *dir, ...)`, `key_move(const char *from_dir, const char *name, const char *to_dir)`
returning NULL or the reason.

- [ ] Failing tests with keys made by `ssh-keygen`: moved with mode 600 and the original gone; taken name; broken key; `.ppk`; public
  key; symbolic link; name starting with `-` or `.`; passphrase or not; target folder not writable.
- [ ] Implement without a command shell (`fork`, `execvp`), tests pass, commit `feat(terminal): take in ssh keys from the card`

### Task 6: `main.c` and `screen.h`

- [ ] `screen.h`: `keypad()` takes its bottom line as an argument; `read_buttons` with no `d9` stops before a button changes twice, so
  no press is lost. The other apps keep their behaviour: `make test` and a build of each.
- [ ] `main.c`: terminal, keypad, Start layer, menu, SSH keys screen, settings.
- [ ] Pictures of every screen and font on the laptop, with `btop`, `tmux` and `vi`. The Review Focus cases under the sanitizers.
- [ ] Commit `feat(terminal): add the app`

### Task 7: Pak and Brick

- [ ] `launch.sh`, `etc/ssh_config`, `make pak` with licences, `adb push`, checksums.
- [ ] The design's checks on the Brick that can be done over `adb`; the rest is listed for the user.
- [ ] `terminal/README.md`, `README.md`, `NOTES.md`, commit `docs(terminal): add the readme`
- [ ] Review of the whole branch against the design, fixes, final push.
