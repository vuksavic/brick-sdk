# MeshCore

Sends and receives [MeshCore](https://github.com/meshcore-dev/MeshCore) messages on the TrimUI Brick, through a companion
radio on its USB port. Typing is [D9](../d9/), the D-pad keypad. Tools → MeshCore.

Tested with a Heltec V3 running the USB companion firmware v1.19.0.

## Connecting the radio

The Brick has two USB-C ports. The radio goes into the one that is not the charging port:
it is always a USB host, powers the radio, and leaves the other one free for `adb`. Put the antenna on
first: sending without one can damage the radio. You can unplug the radio while typing. The text stays.

## Buttons

| Button | Chats | Reading | Writing |
|---|---|---|---|
| D-pad | Pick a chat | Scroll | Aim at a key |
| A | Open | Write | Type |
| B | | | Delete |
| Y, X | Which LEDs, how bright | | Cursor left, right |
| Start, tapped | | | Send |
| Start, held | | | The D-pad moves the cursor |
| Menu | Quit | Back to the chats | Back to reading |

## New messages

While the app is open, a new message flashes the LEDs on top and under Select and Start once, white. In the list of chats,
Y picks which of them, or none, and X how bright. The LEDs flash even when NextUI has them turned off, and go back to
how they were.

## Delivery

The state of each message you sent is next to it. A message to a person shows sending, then delivered, or
no reply when no receipt came in the time the radio expects. A late receipt still counts.

To send a message with no reply again, press Start with nothing typed. It goes out without the path that
failed. If only the receipt was lost, the other side may see it twice.

A message to a channel only shows sent, because nobody confirms those.

## Limits

- A message can have 160 characters. In a channel the radio's name counts too.
- The radio keeps 16 unread messages while the app is closed, then drops the oldest channel messages.
- Contacts and channels come from the radio. Adding them, its settings, and announcing yourself are not
  in the app.
- Only letters, digits and symbols that D9 has can be typed. Received text can have any alphabet the font
  has; emoji show as □.

## Files

Chats are in `/mnt/SDCARD/MeshCore`, one per chat: `channel NAME.txt`, or the start of a person's
public key, with the name in the first line. Each message is a line:

    + 2026-12-20 00:19:47 hello from the brick

The first character is `*` new, `<` read, `.` sending, `+` delivered, `!` no reply, `>` sent to a channel.
A new line in a message is `\n`. Deleting a file deletes that history. `leds.txt` keeps the LED setting.

## Build

```sh
make test   # the protocol against a pretend radio, and the files
make pak    # MeshCore.pak; needs Docker
```

`mesh.h` talks to the radio and `chat.h` keeps the messages. Neither draws anything, so you can put
another interface on them. This one is `main.c`. For a serial port other than `/dev/ttyUSB0` to `3`, run
`./meshcore FOLDER PORT`.
