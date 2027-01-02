# MeshCore

Sends and receives [MeshCore](https://github.com/meshcore-dev/MeshCore) messages on the TrimUI Brick, through a companion
radio on its USB port. Typing is [D9](../d9/), the D-pad keypad. Tools → MeshCore.

Tested with a Heltec V3 running the USB companion firmware v1.19.0.

## Connecting the radio

The Brick has two USB-C ports. The radio goes into the one that is not the charging port:
it is always a USB host, powers the radio, and leaves the other one free for `adb`. Put the antenna on
first: sending without one can damage the radio. You can unplug the radio while typing. The text stays.

A [3D-printable case](case/) holds a Heltec V3 behind the Brick Hammer's screen, plugged into that port. It has not been printed yet.

## Buttons

| Button | Chats | Reading | Writing | Menus |
|---|---|---|---|---|
| D-pad | Pick a chat; left and right jump a screen | Scroll | Aim at a key | Pick a row |
| A | Open | Write | Type | Choose |
| B | | | Delete | Back |
| Y | Options of the chat | Options of the chat | Cursor left | |
| X | Search | | Cursor right | Delete a quick message |
| Start, tapped | Main menu | | Send | |
| Start, held | | | The D-pad moves the cursor | |
| Menu | Quit | Back to the chats | Back to reading | Back |

## First steps

1. Start → Radio → Frequency: pick the preset your local mesh uses. Radios with other values can't hear you.
2. Start → Radio → Name.
3. Start → Announce myself. Two people can write to each other only after each has the other in the contacts, so both
   have to announce themselves. "Nearby" reaches those in direct range, "the whole mesh" goes through repeaters.

## Delivery

The state of each message you sent is next to it.

| To a person or a room | |
|---|---|
| try 2 of 4 | No receipt yet, so the app sends it again by itself. The other side sees it once. |
| delivered | The receipt came, even if late. |
| not confirmed | No receipt after 4 tries. It may have arrived: receipts get lost too. Start with nothing typed tries 4 more times. |

The first two tries take the known path, the next two go to everyone. If the radio keeps messages in a region, the last try
leaves it.

| To a channel | |
|---|---|
| sent | The radio sent it. Nobody confirms channel messages. |
| repeated by 2 | Two different repeaters passed it on. |
| not repeated | No repeater was heard within 20 seconds. Start with nothing typed sends it again. |

A message longer than about 130 characters stays at "sent", because the radio can't report repeats of long packets.

A message you received shows how many repeaters it came through, and its signal. "Direct" means none. Both are gone after
the app closes.

## Options of a chat

Press Y.

- Quick message: your own ready sentences. Call someone: puts `@[name]` into a message. A message that calls you is lighter.
- Flash the LEDs: for every message, only when you are called, or never.
- My name for it: a name only this Brick shows.
- A person: when the radio last heard them, distance, where they are on the map, path; find, trace or forget the path; battery and sensors;
  introduce them to people nearby; remove.
- A channel: its region, its key, its link, remove.
- A link (`meshcore://…`) in a recent message shows up here as "Add".

## Rooms and repeaters

Rooms are in the list of chats, repeaters and sensors under Start → Repeaters and sensors. Y → Log in asks for the
password; empty means as a guest. A room sends its posts only after that. The chat of a repeater is its command line, with
common commands under Y → Commands. New passwords are shown and saved as `***`. Answers that may
have a password in them, as after `get guest.password`, are shown but not saved. Logins and questions are asked up to 3 times.

## Main menu

Press Start in the list of chats.

- Add a channel. With `#` in front, or the name Public, the key comes from the name. For others, type the key or leave it
  empty for a new one.
- Add from links.txt: channels and people from links, a line for each, in the file below.
- Announced, not added: those your radio does not add by itself (Radio → Add who announces themselves).
- Map: where your contacts are, see [below](#map).
- Look for repeaters nearby, with the signal in both directions.
- Packets on air, and the noise.
- Which LEDs flash for a new message, and how bright. They flash even when NextUI has them turned off, and go back to how
  they were.

## Map

![The map with made-up contacts around Seattle: outlines of the coast, repeaters as circles with their names, and a path drawn to the picked contact](img/map.png)

Start → Map shows the contacts that share a position, or "Show on the map" in the options of one of them.

| Button | |
|---|---|
| D-pad | Move |
| L1, R1 | Zoom out, in |
| X | Pick the contact nearest the middle, then the next nearest |
| A, Y | Open its chat, its options |
| B, Menu | Back |

- `+` is you, once Radio → Position is set. A circle is a repeater, `x` a person, a square a room, a triangle a sensor. The
  longer ago the radio heard them, the darker.
- A ring spreads from the repeater that a packet came through, and from who announces themselves. Packets that follow a known
  path don't say which repeater you heard, so they give no ring.
- The line to the picked contact is its path. It is dashed across a repeater that has no position, that you don't have, or
  that can't be told apart from another one.
- At the bottom: contacts with a position, repeaters heard in the last 10 minutes, and the noise in dBm.

The outlines come from a file you make once on a computer with Python 3:

```sh
./map.py LAT LON        # the middle of your map, e.g. 47.60 -122.33
adb push map.txt /mnt/SDCARD/MeshCore/
```

It has towns, rivers, lakes and main roads for 30 km around (a third number changes that, up to 50), and coasts, borders and
large rivers for 500 km. The area you ask for goes to `overpass-api.de`, a public OpenStreetMap server. The file shows where you
are, so think before you share it. `./map.py 50 15 0 2500` makes one of all of Europe, without roads, small rivers and villages.
For roads and villages of whole countries, download their `.osm.pbf` files from [Geofabrik](https://download.geofabrik.de/europe.html),
`pip install osmium`, and add the files to the command.

For every street of a city, make a file of its own from that of the country:

```sh
./map.py --city vienna 48.21 16.37 12 austria-latest.osm.pbf   # 12 km around the middle, 30 at most
adb push cities /mnt/SDCARD/MeshCore/
```

The app loads a city when it is in view at 16 km across or closer, shows the small streets from 8 km, and drops it when you zoom out beyond 32 km. You can have as many as you like.

Without a file the map has rings at round distances.

Map data © [OpenStreetMap](https://www.openstreetmap.org/copyright) contributors, ODbL, and
[Natural Earth](https://www.naturalearthdata.com/). The look follows [viz1090](https://github.com/nmatsuda/viz1090) by Nathan
Matsuda. The font is Terminus.

## Settings of the radio

Start → Radio. They are kept in the radio, so they also hold for other apps that use it. A row is missing when the radio or
its firmware doesn't have the setting.

- Name, frequency, power, region, position, and whether the position goes out when you announce yourself.
- Pass on the messages of others: only on the few frequencies the firmware allows, which are not those of most meshes.
- Add who announces themselves: people, repeaters, rooms and sensors apart, and from how far. A full radio can replace the
  oldest contact, but never a favourite (an option of each contact).
- Send receipts twice: fewer messages look lost, for a little more airtime.
- Who may read my battery, position and sensors: nobody, chosen people or everyone. You choose them in the options of their
  chats, under "May read of mine". Without the battery, nobody gets the other two either.
- GPS: on or off, and how often it looks.
- Command for the radio, from protocol 14: for what has no row here, like `get buzzer` or `set pin 123456`. The
  [list of commands](https://github.com/meshcore-dev/MeshCore/blob/main/docs/cli_commands.md) is mostly for repeaters.
- Restart.

Factory reset and private keys are left out: a wrong press would cost you your identity on the mesh.

## Limits

- A message can have 160 characters. In a channel the radio's name counts too.
- The radio keeps 16 unread messages while the app is closed, then drops the oldest channel messages.
- No QR codes, and no radios over Bluetooth or Wi-Fi.
- Mind the frequency, power and airtime that are legal where you are. The app doesn't check them.
- Only letters, digits and symbols that D9 has can be typed. Received text can have any alphabet the font
  has; emoji show as □.
- Messages, receipts and channels were tested with the Heltec. What came after them (retries, menus, rooms, repeaters,
  radio settings) ran only against a pretend radio so far.

## Files

Chats are in `/mnt/SDCARD/MeshCore`, one per chat: `channel NAME.txt`, or the start of a person's
public key, with the name in the first line. Each message is a line:

    + 2026-12-20 00:19:47 hello from the brick

The first character is `*` new, `<` read, `.` sending, `+` delivered, `!` not confirmed, `>` sent to a channel,
`=` repeated. A new line in a message is `\n`. Lines with `%` are the settings of the chat. Deleting a file deletes that
history.

In the same folder, `quick.txt` has the quick messages and `links.txt` the links, a line for each. `leds.txt` keeps the LED
setting, `map.txt` has the outlines of the map, and `cities/` the streets. A channel's link has its key in it: whoever has it can read the channel.

## Build

```sh
make test   # the protocol against a pretend radio, and the files
make pak    # MeshCore.pak; needs Docker
```

`mesh.h` talks to the radio, `chat.h` keeps the messages, `keys.h` has the keys, `reply.h` puts answers into words and `map.h` does the sums of the map. None
of them draws anything, so you can put another interface on them. This one is `main.c`, `menu.h` and `map_view.h`. For a serial port other than `/dev/ttyUSB0` to `3`, run
`./meshcore FOLDER PORT`.
