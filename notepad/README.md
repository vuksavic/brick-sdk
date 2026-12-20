# Notepad

Writes plain text notes on the TrimUI Brick with [D9](../d9/), the D-pad keypad. Tools → Notepad.

The list shows the newest note first, named by its first line.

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

Saving is automatic: one second after the last change, and on leaving the note or the app. If it
fails, the note stays open and says why, and pressing Menu again leaves without saving. A note
with no text is removed.

Notes are `/mnt/SDCARD/Notes/*.txt`, named by the time they were made, and any other `.txt` file you put
there shows up too. The limit is 8192 characters. A longer file, or one with characters D9 cannot type
(anything outside ASCII), is listed but does not open, because saving it from here would lose something.
Changing a note with Windows line ends turns them into plain ones.

```sh
make test   # the note files
make pak    # Notepad.pak; needs Docker
```

`notes.h` reads and writes the files, `main.c` is the list and the saving. Typing, the keypad and the
controller come from `../d9/sdl`.
