# Terminal: a shell and SSH client for the Brick, typed with D9

Status: approved 2026-12-31, with GohuFont 8 in place of 11 and 14. Device facts: `../NOTES.md`. Plan:
`2026-12-31-terminal-plan.md`. "My call" marks what the user approved but did not ask for.

## Intent

Pick up the Brick, open a shell, and connect to other machines over SSH. The keyboard is [D9](../d9/), so there is
no on-screen keyboard to steer a cursor over. It replaces `Terminal.pak` (TermSP), which was removed on 2026-12-31.

## Goals

- `Terminal.pak`: opens on a shell prompt and runs full-screen programs such as `btop`, `tmux` and `vi`.
- `ssh`, `tmux`, `btop` and `pfetch` come with it.
- SSH keys: the user's own are copied over from the laptop, and new ones can be put in from the SD card.
- A choice of fonts, with the classic Mac bitmap fonts at whole pixels.

## Non-goals

- Tabs and split windows. `tmux` does both.
- Mouse, pictures, clickable links, and a clipboard.
- An SSH server on the Brick.
- `bash`, `git` and other tools. The shell stays the Brick's own `ash`. They can be added to the pak later.
- A list of hosts to pick from. `~/.ssh/config` gives hosts short names, which are quick to type.

## Approaches

| Approach | Trade-off |
|---|---|
| **Our own app around `libvterm` (picked)** | `libvterm` (MIT, C) turns a program's output into a grid of characters. We draw the grid and handle fonts and D9, as in our other apps |
| Change TermSP | Runs on the Brick already, but its on-screen keyboard has to come out and D9 go into code we don't know |
| Write the terminal logic too | No library, but years of odd cases in escape sequences to get wrong |

## Screen

Everything is drawn at 1024x768. With Monaco 9 at double size a character is 12x22 pixels, which gives 85 columns and
34 rows.

```
 ~ # ssh home                                      with the keypad: 19 rows
 Enter passphrase for key '/root/.ssh/id_ed25519':
 ▮

 1 .,?!   2 abc   3 def            X b
 4 ghi    5 jkl   6 mno        Y a     A c
 7 pqrs   8 tuv   9 wxyz           B 2
 * '-":   0 sp ↩  # (@)#
 Start enter   L1 delete   R1 digit   L2 shift   R2 space
```

- **The keypad covers the lower part and the terminal keeps its size.** The view moves so the cursor's row stays in
  sight. Programs never see a resize when the keypad comes and goes, and `btop`, which wants 80x24, keeps running.
  My call.
- The app opens with the keypad shown. Hidden, the terminal has the whole screen, with nothing else on it.
- The app's own parts are neutral grays, as in every app here. The colours that programs send are shown as sent,
  because in `btop` and `ls` they carry meaning. My call.
- The cursor is a filled block. It is the one bright element.

## Typing

D9 itself does not change. Its characters go to the program as soon as they are final:

- **Chorded:** at once.
- **Multi-tap:** when the letter settles, after 0.8 s or on the next press. Until then it is drawn underlined at the
  cursor. While a program asks for a password with the echo turned off, a dot stands in for it.
- Delete removes a letter that has not been sent yet, and otherwise sends a backspace.

D9 has no Ctrl, Esc or Tab, so holding Start, which already turns the D-pad into arrow keys, gives the rest. The
layout is my call:

| Button | Keypad shown | Start held | Keypad hidden |
|---|---|---|---|
| D-pad | Aim | Arrows | Arrows |
| A (right) | Character | Ctrl, for the next character | Enter |
| B (bottom) | Character | Esc | Esc |
| X (top) | Character | Tab | Tab |
| Y (left) | Character | Alt, for the next character | Show the keypad |
| L1, R1 | Delete, digit | Page up, page down | Page up, page down |
| L2, R2 | Shift, space | Home, End | Home, End |
| Select | Chorded or multi-tap | Hide or show the keypad | Show the keypad |
| Start, tapped | Enter | | Enter |
| Menu | Menu | | Menu |

- In multi-tap mode Y and X are the left and right arrows, as they are the cursor buttons there.
- While Start is held the keypad shows this layer in place of the letters, so nobody has to remember it.
- Ctrl and Alt stay lit until the next character. Pressing them again turns them off.
- Ctrl+C is Start+A, then `c`. The `tmux` prefix is Start+A, then `b`.
- Page up and down scroll through the last 2,000 lines. In a full-screen program they go to the program.
- Arrows, delete and the page keys repeat while held, with D9's timing.

## Menu

Menu opens a list instead of quitting at once, because quitting ends the shell and what runs in it. Menu with Vol
stays NextUI's brightness.

```
 Font        Monaco 9
 Size        2x                85 x 34
 SSH keys    2
 Quit
```

Left and right change a value, and the terminal, still visible above the list, shows the result. Font, size, typing mode and whether the
keypad is shown are saved. Typing `exit` in the shell also quits. A font change resizes the terminal.

## Fonts

| Font | Kind | Characters at the first size | From |
|---|---|---|---|
| Monaco 9 | Pixels | 85x34 | waybackmac.com, Mac OS 8 |
| Monaco 12 | Pixels | 73x25 | the same |
| ProFont 9 | Pixels | 85x34 | tobiasjung.name, MIT |
| GohuFont 8 | Pixels | 85x34 | github.com/hchargois/gohufont, WTFPL |
| SauceCodePro | Smooth | about 85x30 | Nerd Fonts, OFL |
| Menlo, SF Mono, Courier | Smooth | about 85x32 | waybackmac.com |
| JetBrains Mono | Smooth | about 85x29 | already in `fonts/` |

- Pixel fonts are drawn at 2x or 3x without smoothing. Smooth fonts have three sizes: 20, 24 and 28 pixels.
- These are all the monospace families on waybackmac.com.
- GohuFont 8 is the font's 11-pixel size, which is 8 points. It is the "uni" variant, which has č, š, ž and Cyrillic.
- **Missing characters.** The Mac fonts there have about 230 characters: no č, š or ž, no Cyrillic, no lines and no
  braille. The app draws lines, blocks and braille itself, so `tmux` borders and `btop` graphs meet without gaps in every
  font. Anything else comes from JetBrains Mono, then from SauceCodePro, which has the icons.
- **Licences.** Monaco, Menlo, SF Mono and Courier belong to Apple and may not be passed on. `fonts.sh` downloads all fonts
  into a git-ignored folder, checks their checksums and converts them. The repository and any published pak leave the
  Apple fonts out, and the menu lists only the fonts it finds.

## Programs

| Program | Source |
|---|---|
| `ssh`, `scp`, `sftp`, `ssh-keygen`, `ssh-agent`, `ssh-add` | OpenSSH, built from source with OpenSSL inside |
| `tmux` | Built from source with `libevent` and `ncurses` inside |
| `btop`, `pfetch` | Their projects' own static builds for this processor (1.4.8 and 3.1.1) |

- `deps.sh` gets fixed versions and checks their checksums, as in `radio/`. OpenSSH is built here because it handles
  the private keys.
- They live in the pak's `bin/`, first in `PATH`. Nothing is installed into the system.
- The Brick has no UTF-8 locale, and `tmux` refuses to start without one. The pak brings `C.UTF-8` and points
  `LOCPATH` at it. It also brings the `tmux-256color` terminal description. `TERM` is `xterm-256color`, which the
  Brick has.
- Our build of `ssh` reads its defaults from an `ssh_config` in the pak. The user's own `config` still wins.
- `tmux` sessions should outlive the app, until the Brick is switched off. To be checked under NextUI.

## SSH keys

Keys live in `/root/.ssh`, folder mode 700 and files 600. OpenSSH looks there whatever `HOME` says. It is on the internal
storage: the SD card's file system has no file permissions, so `ssh` refuses keys on it, and anyone with a card
reader could copy them. A system reset may erase the folder, so the Brick should never hold the only copy.

**Keys you already have.** They can also be copied over USB with `adb`, without the SD card. Keys never go into the
repository or the pak.

**New keys.** Put the file into `Keys/` on the SD card and open Menu, SSH keys:

- The screen lists the keys on the Brick with type, fingerprint, and whether they have a passphrase, and below them the
  files waiting in `Keys/`.
- A moves a waiting key: it is written to `/root/.ssh` with mode 600, read back and compared, and only then deleted from
  the card. A key with the same name is never overwritten, the app says so instead.
- Only OpenSSH and PEM private keys are taken. For a PuTTY `.ppk` file it says to convert it with `puttygen`.
- Deleting from a card does not wipe it. The screen says so for a key without a passphrase.

**Passphrases.** The app starts `ssh-agent` and the pak's `ssh_config` sets `AddKeysToAgent`, so a passphrase is typed
once until the app quits. The unlocked key is kept in memory only.

**The risk.** The Brick has no lock and `adb` gives root to anyone with a USB cable. A key with a passphrase stays
useless to them unless the app is open and the key unlocked. A key without one can be used and copied by whoever holds
the Brick. `ssh-keygen -p` can add one.

## Parts

`terminal/`, on the branch `feat/terminal` from `main`:

| File | Does |
|---|---|
| `term.h` | Starts the shell on a pseudo-terminal, feeds `libvterm`, keeps the scrolled lines |
| `keys.h` | Turns buttons and D9's characters into the bytes a terminal sends |
| `glyphs.h` | Loads fonts, caches characters as textures, draws lines, blocks and braille |
| `sshkeys.h` | Lists keys and moves new ones in |
| `main.c` | Draws the screens and handles the menu |
| `deps.sh`, `fonts.sh` | Get and build the programs and the fonts |
| `test.c`, `Makefile`, `launch.sh`, `README.md` | As in the other apps |

`d9/sdl/d9.h` stays as it is. `keypad()` in `screen.h` gets its bottom line as an argument, since the other apps
describe Start differently.

Only changed characters are drawn again, and output is read until the program pauses or a frame is due. A program that
prints without end must not block the buttons, so Ctrl+C always works.

## When something goes wrong

| Case | What happens |
|---|---|
| The shell does not start | The reason, and Menu quits |
| The shell ends at once | Its last output stays on screen with its exit code |
| A saved font is missing | JetBrains Mono, which is always in the pak |
| No `Keys/` folder | The SSH keys screen says where to put files |
| Wi-Fi drops | `ssh` notices after about 45 s and returns to the prompt (`ServerAliveInterval 15`) |

## Checks

- On the laptop, `make test`: each button in each mode gives the right bytes, multi-tap letters are sent once, delete
  before and after sending, Ctrl and Alt, scrolling, key files that are real, broken, already there or `.ppk`, and interrupted moves.
- On the laptop, pictures of the real screen in every font with `btop`, `tmux` and `vi` running.
- On the Brick: `ssh` with a key to a real machine, `tmux` detach and return, `btop`'s own processor use, a program that
  prints without end, and all fonts at reading distance.

## Open

- Typing speed. The Start layer is a first guess, to be tuned on the device like D9's timing.
- Whether the power button sleeps the Brick inside this app. It probably does nothing, as in the other apps.
