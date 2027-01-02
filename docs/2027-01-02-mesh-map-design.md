# Mesh map: who is where, in the MeshCore app

Status: approved 2027-01-02, with a second, coarser layer of outlines after the contacts turned out to lie far apart. The app today: `../meshcore/README.md`. Device facts: `../NOTES.md`.

## Intent

See the mesh as a place instead of a list: which repeaters are around, which one you hear right now, and how your
messages reach a person. The look follows [viz1090](https://github.com/nmatsuda/viz1090) by Nathan Matsuda: thin
outlines on black, a pixel font, labels in brackets, and motion only when something happened. His map shows planes;
this one shows contacts.

It is also the first of several radio screens in this style, so what it teaches carries over to a plane radar.

## Goals

- A map of every contact that shares a position, and of yourself when your position is set.
- A ring from the repeater that a packet came through, as it comes in.
- The path to the picked contact, drawn through its repeaters.
- Rivers, lakes, main roads and towns under it, from one file on the SD card. No internet on the Brick.
- Works without that file, with distance rings in its place.

## Non-goals

- Map pictures (tiles), streets, search, directions.
- Downloading maps on the Brick.
- Finding the position of contacts that don't share one.
- Position history. Contacts announce themselves too rarely for trails to say much.
- A shared map library. The plane radar can take the code out of here when it exists.

It fails if the map is pretty but doesn't answer "can I reach them, and through whom".

## Approaches

| Outlines from | Trade-off |
|---|---|
| Nothing, only distance rings | Least work, little of the look. Kept for when there is no map file |
| Natural Earth, as in viz1090 | Covers the world, but is nearly empty at the size of a city |
| OpenStreetMap | Detailed enough for a city, too much to fetch and draw for a country. Needs a credit on screen |
| **Both (picked)** | Natural Earth for 500 km around, OpenStreetMap for the 50 km around you. Needs a script on the laptop once per area |

## Screen

```
|----|---------| 10 km                                  N
          .  :  .
        :  (o)----- Hill rpt           ~~~~~
          ' : '  |  12 km NE        ~~~     ~~~~
             \   |  just now     ~~~
              \                ~~     Townsville
               o Bridge rpt ~~~
              /
        + me                     x Ana
                                   3 h ago
 [pos 12/31] [heard 4] [noise -112]     © OpenStreetMap
 A: open  Y: options  X: next  L1 R1: zoom  Menu: back
```

Drawn at 512x384 and doubled without smoothing, so every line is two real pixels wide. That also matches the units of
`screen.h`. Text on the map is Terminus 12, the font of viz1090 (SIL Open Font License), without smoothing.

Only grays, from the darkest: distance rings, roads, water, town names, older contacts, recent contacts, the picked one.

| Mark | |
|---|---|
| `+` | You |
| Circle | Repeater |
| `x` | Person |
| Square | Room |
| Triangle | Sensor |

A contact fades in three steps: heard within an hour, within a day, longer ago. A small arrow at the edge points to the
picked contact when it is off the screen.

**Labels** have the name, then distance and when it was last heard. Each tries eight places around its mark, the picked
contact first and then the most recently heard. When none is free it loses its second and third line, then its name. A
thin line joins it to its mark. viz1090 pushes labels apart with forces; fixed places are less code, hold still and can
be tested.

**Tags** at the bottom: contacts with a position out of all, repeaters heard in the last 10 minutes, and the noise, which
costs no airtime to ask.

## Ring and path

Every packet the radio hears reaches the app already. A flooded packet lists the repeaters it went through, and the last
one is the one we heard. The ring spreads from that one for half a second. An announcement also gives a ring to the
contact it is from.

A packet sent by a known path only lists the repeaters still ahead, so it gives no ring.

Repeaters in a path are named by the first one to three bytes of their key. When two repeaters in the contacts share
them, the map doesn't guess: no ring, and the path is dashed there. It is also dashed across a repeater without a
position. A contact with no known path gets no line.

## Buttons

| Button | |
|---|---|
| D-pad | Move the map |
| L1, R1 | Zoom out, in: from 2 to 1024 km across, doubling |
| X | Pick the contact nearest the middle; again: the next nearest |
| A | Open the chat of the picked contact |
| Y | Its options |
| B, Menu | Back to where the map was opened from |

It opens from Start → Map, and from "Show on the map" in the options of a contact with a position, which picks it. The
first time it shows nine in ten of the contacts, so a single one far away doesn't shrink the rest. Later it stays where
you left it until the app closes.

With no positions at all it says so, and how to set your own: Start → Radio → Position.

## Map file

`meshcore/map.py LAT LON [KM]` runs on the laptop with plain Python and writes `map.txt`, which goes to
`/mnt/SDCARD/MeshCore/`. KM is how far the fine layer reaches from the middle, 50 at most. The coarse one reaches 500 km,
or as far as a fourth number says: `./map.py 50 15 0 2500` is all of Europe, with no fine layer.
Country files from Geofabrik as further arguments give the fine layer of whole countries, with bends under 50 m dropped. The
public server refuses that much: it cut us off after 11 squares of one degree.

Cities are files of their own, `cities/NAME.txt`, with all streets (`s`), finer main roads and water, and the names of
neighbourhoods. One at a time is in memory, after the lines of `map.txt`: loaded in view at 16 km across or closer, dropped
beyond 32 km. Small streets show from 8 km: at 16 km they
halved the speed on the Brick. Inside its box the lines of `map.txt` are left out, except borders.

```
# © OpenStreetMap contributors, ODbL. Coarse layer: Natural Earth, public domain.
W 47.10000,-123.10000 47.20000,-123.00000
B 49.00000,-123.00000 49.00000,-122.50000
T 47.60383,-122.33006 Seattle
w 47.60123,-122.33456 47.60200,-122.33510
r 47.61000,-122.30000 47.61900,-122.30100
t 47.60383,-122.33006 Seattle
```

Water, border, road, town. Capitals are the coarse layer. The fine one is drawn up to 64 km across, and hides the
coarse water there. The script joins pieces of a road, drops waters under 300 m and bends under 25 m. A test on a 60 km
square around Seattle took 2 seconds to download 16 MB, and came to about 30,000 points before joining: some 600 kB.

The script sends the area you give it to `overpass-api.de`, a public OpenStreetMap server. Natural Earth is downloaded
whole from GitHub. `map.txt`
shows where you are, so `.gitignore` lists it.

A line the app can't read is skipped and counted in the log.

## Parts

| File | |
|---|---|
| `map.h` (new) | Reads `map.txt`, turns positions into pixels, places labels, finds the repeater for an id. No SDL, so `test.c` covers it |
| `map_view.h` (new) | Draws, and handles the buttons. Part of `main.c`, like `menu.h` |
| `map.py` (new) | Makes `map.txt` |
| `menu.h` | The two rows, and the ring when a packet comes in |
| `main.c` | One more view, redrawn each frame only while a button is held or a ring spreads |

The outlines are drawn into a texture that is made again only when the map moves. Positions come from strangers: those
outside ±90 and ±180 degrees are ignored, and names go through the same cleaning as everywhere in the app.

## Checks

- `make test`: pixels and back, zoom limits, a broken `map.txt`, labels that never overlap, ids that match none, one or
  two repeaters, each kind of packet, positions out of range.
- On the laptop against a pretend radio with 30 contacts around Seattle, with screenshots.
- On the Brick: at least 30 frames a second while moving over the Seattle file, and the app's other screens unchanged.
- With the real radio: only reading. Nothing is sent to the mesh without asking first.

## What the real contacts look like

Counted on 2027-01-02: 16 of 19 share a position, 14 repeaters and 2 people, over about 650 x 390 km. Two repeaters
share their first byte. No path is known, and the Brick's own position is not set, so paths and distances show up only
later. Some senders' clocks are years off, so age goes by when the radio last changed the contact, not by the
announcement's own time.

## Left to the builder

The exact grays, the size of the marks, the length of the scale bar, and how fast the map moves while the D-pad is held.
