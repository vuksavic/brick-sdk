# Notepad

Writes plain text notes on the TrimUI Brick with [D9](../d9/), the D-pad keypad. Tools → Notepad.

**The list** shows the newest note first, named by its first line.

| Button | List | Note |
|---|---|---|
| D-pad | Pick a note | Aim at a key |
| A | Open | Type |
| B | Delete, after a question | Delete before the cursor |
| Y, X | | Cursor left, right |
| Start, held | | The D-pad moves the cursor |
| Select | | Multi-tap or chorded |
| Menu | Quit | Back to the list |

That is multi-tap mode, the one it starts in. A new line is the second character of key 0: tap DOWN,
hold DOWN, press A twice.

**Saving** is automatic: one second after the last change, and on leaving the note or the app. If it
fails, the note stays open and says why, and pressing Menu again leaves without saving. A note
with no text is removed.

**The files** are `/mnt/SDCARD/Notes/*.txt`, named by the time they were made. Any `.txt` file put
there shows up too. A note can have 8192 characters, and only the ones D9 can type (ASCII). Other files
are listed but do not open, because saving them from here would lose something. Windows line ends become
plain ones when such a note is changed.

```sh
make test   # the note files
make pak    # Notepad.pak; needs Docker
```

`notes.h` reads and writes the files, `main.c` is the list and the saving. Typing, the keypad and the
controller come from `../d9/sdl`.
