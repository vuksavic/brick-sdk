# Terminal

A shell on the TrimUI Brick, typed with [D9](../d9/), the D-pad keypad. Tools → Terminal. It comes with tmux,
btop, pfetch and OpenSSH (`ssh`, `scp`, `sftp`, `ssh-keygen`, `ssh-add`).

| Button | Keypad shown | Start held | Keypad hidden |
|---|---|---|---|
| D-pad | Aim at a key | Arrows | Arrows |
| A | Type | Ctrl, for the next character | Enter |
| B | Type | Esc | Esc |
| X | Type | Tab | Tab |
| Y | Type | Alt, for the next character | Show the keypad |
| L1, R1 | Delete, digit | Page up, page down | Page up, page down |
| L2, R2 | Shift, space | Home, End | Home, End |
| Select | Multi-tap or chorded | Hide the keypad | Show the keypad |
| Start, tapped | Enter | | Enter |
| Menu | Font, size, bell, SSH keys, quit | | The same |

Ctrl+C is: hold Start, press A, let go, then type `c`. In multi-tap, a letter stays underlined until it is
final, and only then goes to the program. At a password prompt it is a dot.

The keypad covers the lower part of the screen, and the rest follows the cursor. The program still has the whole screen,
so hide the keypad for btop. Page up and down scroll through the last 2000 lines, unless a full-screen program
is running, which gets the keys itself.

A bell flashes the LEDs on top and under Select and Start once, white. The menu picks which of them, how bright, or none.
They flash even when NextUI has the LEDs turned off, and go back to how they were.

Quitting ends the shell and what runs in it. tmux sessions go on until the Brick is turned off:
`tmux a` returns to them.

## SSH keys

Put a private key into the folder `Keys` on the SD card, then Menu → SSH keys → A. The app moves it to
`/root/.ssh`, on the internal storage, because the SD card has no file permissions and `ssh` refuses keys that
others can read. Deleting a file does not wipe the card, so give the key a passphrase.

```sh
ssh -i ~/.ssh/mykey me@example.org
```

A passphrase is asked for once, then `ssh-agent` keeps the key unlocked until you quit the app. `/root/.ssh/config`
works as usual.

## Fonts

Monaco 9 and 12, ProFont 9, GohuFont 8, SauceCodePro, Menlo, SF Mono, Courier and JetBrains Mono. The small bitmap
fonts are drawn at two or three times their size, on whole pixels. Lines, blocks and braille are drawn by the app, so
boxes and graphs have no gaps. There are no Chinese, Japanese, Korean or emoji characters: those show as a box.

`fonts.sh` downloads the fonts, and none of them are in this repository. Monaco, Menlo, SF Mono and Courier belong
to Apple, so do not pass on a pak that has them. Without a font file, the app leaves that font out of the menu.

## Build

```sh
make deps         # libvterm, for the tests on this machine
make fonts        # into ttf/; needs Python with fonttools, brotli and pillow
make deps-brick   # libvterm, OpenSSH, tmux and btop for the Brick, and pfetch; needs Docker
make test         # keys, shapes, SSH keys and the terminal
make pak          # Terminal.pak; needs Docker
```

`term.h` runs the shell in a grid of characters with [libvterm](https://www.leonerd.org.uk/code/libvterm/), `keys.h`
turns buttons into its keys, `glyphs.h` and `shapes.h` draw characters, `sshkeys.h` moves the SSH keys, `bell.h`
flashes the LEDs, and `main.c` is the screens. Typing, the keypad and the controller come from `../d9/sdl`.
