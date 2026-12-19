# MeshCore

Sends and receives [MeshCore](https://github.com/meshcore-dev/MeshCore) messages on the TrimUI Brick, through a companion
radio on its USB port. Typing is [D9](../d9/), the D-pad keypad. Tools → MeshCore.

Tested with a Heltec V3 running the USB companion firmware v1.19.0.

**The cable.** The Brick has two USB-C ports. The radio goes into the one that is not the charging port:
it is always a USB host, powers the radio, and leaves the other one free for `adb`. Put the antenna on
first, because sending without one can damage the radio. It can be unplugged and plugged back in at any
time; what is being typed stays.

| Button | Chats | Reading | Writing |
|---|---|---|---|
| D-pad | Pick a chat | Scroll | Aim at a key |
| A | Open | Write | Type |
| B | | | Delete |
| Y, X | | | Cursor left, right |
| Start, tapped | | | Send |
| Start, held | | | The D-pad moves the cursor |
| Menu | Quit | Back to the chats | Back to reading |

**What happened to a message** is shown next to it. To a person: sending, then delivered, or no reply when
no receipt came in the time the radio expects. A receipt that comes late still counts. With nothing typed,
Start sends a message without a reply again, this time without the path that did not work; if only the
receipt was lost, the other side may see it twice. To a channel: sent, because nobody confirms those.

**Length.** A message can have 160 characters. In a channel the radio's name counts too.

**Limits**

- The radio keeps 16 unread messages while the app is closed, then drops the oldest channel messages.
- Contacts and channels come from the radio. Adding them, its settings, and announcing yourself are not
  in the app.
- Only letters, digits and symbols that D9 has can be typed. Received text can have any alphabet the font
  has; emoji show as □.

**The files** are in `/mnt/SDCARD/MeshCore`, one per chat: `channel NAME.txt`, or the start of a person's
public key, with the name in the first line. Each message is a line:

    + 2026-12-20 00:19:47 hello from the brick

The first character is `*` new, `<` read, `.` sending, `+` delivered, `!` no reply, `>` sent to a channel.
A new line in a message is `\n`. Deleting a file deletes that history.

```sh
make test   # the protocol against a pretend radio, and the files
make pak    # MeshCore.pak; needs Docker
```

`mesh.h` talks to the radio, `chat.h` keeps the messages, `main.c` is the screens. Neither header draws
anything, so another interface can use them. `./meshcore FOLDER [PORT]` takes another serial port than
`/dev/ttyUSB0` to `3`.
