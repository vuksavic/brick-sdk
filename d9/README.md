# D9: a T9 revival for controllers

Type on a phone keypad with a D-pad. The D-pad aims at one of nine keys, and a button types the
letter. It is a text entry method for handhelds and gamepads that have no keyboard and no stick.

**Status: first version.** Both apps run on the TrimUI Brick. Typing speed is not measured
yet. The first app built on it is the [notepad](../notepad/). The goal after that is a MeshCore client for the Brick, where this would be the keyboard for
messages.

**Credit:** the core idea, aiming at a 3x3 grid with one thumb and picking the letter with the
other, comes from the **Danzeff keyboard** by Danzel and Jeff Chen, made for PSP homebrew around
2006. See [Prior art](#prior-art).

## Aiming

Lay the D-pad over a phone keypad. Released, it rests on 5. Diagonals reach the corners.

```
 ←↑ 1 .,?!    ↑ 2 abc    ↑→ 3 def
 ←  4 ghi     ·  5 jkl   →  6 mno
 ←↓ 7 pqrs    ↓  8 tuv   ↓→ 9 wxyz
↓↓← *  '-":   ↓↓ 0 space   ↓↓→ #  (@)#
```

The bottom row is a quick tap of DOWN, then DOWN again and hold. That is 0. Add LEFT for `*` or
RIGHT for `#`. Tapping DOWN twice and then holding LEFT or RIGHT works too.

The D-pad only aims. It cannot type by itself, because every release lands on 5 and rolling to a
corner passes through a neighbouring key. A second button types.

## Two modes

A setting switches between them. Both use the same keys and the same characters.

| Mode | How it types | Example: `b` | Trade-off |
|---|---|---|---|
| **Chorded** | Each face button is one character of the aimed key | hold ↑, press X | One press per letter, but the button order has to be learned |
| **Multi-tap** | A steps through the characters of the aimed key | hold ↑, press A twice | Familiar from old phones, but takes more presses |

Characters per key, in order:

| Key | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 0 |
|---|---|---|---|---|---|---|---|---|---|---|
| | `.,?!1` | `abc2` | `def3` | `ghi4` | `jkl5` | `mno6` | `pqrs7` | `tuv8` | `wxyz9` | space, new line, `0` |

`*` and `#` hold the symbols, four at a time. R1 goes to the next four, and around:

| Key | First four | R1 | R1 twice | R1 three times |
|---|---|---|---|---|
| `*` | `' - " :` | `/ ; \ *` | ``~ _ ` \|`` | |
| `#` | `( @ ) #` | `+ & = %` | `< $ > ^` | `[ { ] }` |

With `. , ? !` on key 1, that is every symbol in ASCII. Opening brackets are on the left button and
their closing ones on the right, except `{ }`, which are top and bottom.

In chorded mode the first four characters sit on the face buttons, clockwise from the left:

| Character | 1st | 2nd | 3rd | 4th |
|---|---|---|---|---|
| Position | left | top | right | bottom |
| Brick button | Y | X | A | B |

In multi-tap mode only A types, so the other three edit. Everyday typing then needs just the D-pad
and these four buttons:

| Y | X | A | B |
|---|---|---|---|
| Cursor left | Cursor right | Next character of the key | Delete before the cursor |

At the end of the text, X also finishes the current letter, so `aa` is A, X, A. Chorded mode types
at the cursor too, but has no button to move it. In both modes, holding Start turns the D-pad into
cursor keys, including up and down.

## Details still open to change

These are first guesses, to be tuned on the device.

| Button | Both modes |
|---|---|
| L1 | Delete before the cursor |
| R1 | Digit of the aimed key (the only chorded way to 1, 7 and 9). On `*` and `#`, the next four symbols |
| L2 | Shift, for the next letter only |
| R2 | Space, without aiming at 0 |
| Select | Switch mode |
| Start | Held: the D-pad moves the cursor |

- **Repeat:** delete and the cursor buttons repeat while held, after 400 ms and then every 45 ms.
  Pressing another button stops it.
- **Bottom row:** the first tap of DOWN lasts at most 250 ms and the second starts within 250 ms of its
  release. If a button typed something during the first tap, it does not count, so `t` then `u`
  on key 8 stays `tu`. The row lasts until the D-pad is released, so the thumb can roll between
  `*`, 0 and `#`.
- **Multi-tap:** a letter is final after 800 ms without a press, when the aim changes, or when
  another button is pressed. So a double letter needs either a pause or a quick release and re-aim.
- **Face button order:** left, top, right, bottom is also Steam's classic Daisywheel order (X, Y,
  B, A). Danzeff puts its letters on left, bottom, right instead, and keeps the top for
  punctuation.

## Name

- **D9** = D-pad + 9 keys. It is a working name.
- In research this is a **text entry method**. "Input method" also works, but usually means the
  operating system's software for it (IME).
- Holding a direction while pressing a button is **chorded** entry. Cycling letters with repeated
  presses is **multi-tap**. The 2 = abc, 3 = def letter layout is the one in ITU-T E.161.
- D9 is **not T9**. T9 ("Text on 9 keys") is proprietary
  [predictive software by Tegic](https://en.wikipedia.org/wiki/T9_(predictive_text)): one press
  per key, and a dictionary guesses the word. D9 has no prediction. "T9 revival" refers to the
  keypad and the feel.

## Prior art

Searched on 2026-12-19. **Neither mode is new.** Each has a close precedent.

### Danzeff keyboard (PSP, around 2006): the origin

Its readme gives the credit: "Danzeff is an OSK by Danzel and Jeff Chen" [1]. It also explains the
method:

> Use the analog stick to select which square to chose from, and then press the button (X O [] /\\)
> in the direction of the letter you want to input. [2]

Letting go of the stick selects the centre square, as in D9. The layout is alphabetical but is not
a phone keypad. These are the lowercase rows from its source [3], each square in the order top,
left, bottom, right (`\010` is backspace):

```c
{ ",abc",  ".def","!ghi" },
{ "-jkl","\010m n", "?opq" },
{ "(rst",  ":uvw",")xyz" }
```

A 2007 guide to AFKIM, a PSP chat client, taught it like this:

> It might take some time to get used to this format, but in no time you'll be able to type out a
> message with decent speed. [4]

The earliest use found is PSPsms, a homebrew SMS sender dated 2006-06-02 "using Danzeff
keyboard" [5]. The source is BSD licensed. D9 takes the idea, not the code.

ScummVM's PSP port moved it to the D-pad in 2009: "I've made a modified version of the Danzeff
keyboard that works with the D-Pad" [6].

### Ctl9 (PC, 2023): chorded mode, almost exactly

Ctl9 (T9 keyboard for Controllers) calls itself "just a proof of concept" and says it is inspired
by the AFKIM keyboard, which is Danzeff [7].

> Hold the left joystick towards the direction of the button you wish to press, and use the action
> keys to press a button / letter [7]

Its layout file uses the phone keypad with 5 at rest, and accepts the D-pad as well as the stick
[8]. This is the closest match to D9's chorded mode. The repository's last push was on the day it
was created.

### Nvidia patent application (2013): multi-tap mode

US 2014/0329593 A1, "Text entry using game controller" [9], picks a section of a 3x3 grid "by
moving a joystick, or by pressing a direction pad", then counts taps:

> Then each time the user taps, or presses, the selection button, which is the "A" button 203 in
> the input device, a corresponding character displays in the data entry box 202. [9]

The centre is selected "whenever the joystick is released" [9], but holds no letters in the main
example. Google Patents lists the application as abandoned. That is not legal advice, and this was
not a full patent search.

### Others

- **Steam Daisywheel**, described by Input Labs: "Thumbstick direction pre-selects a group of 4
  characters, final selection is made with ABXY buttons." [10] It has eight groups and no centre.
  Input Labs also tested a keypad-style variant, "adapted for having no center key" [10].
- **padshell** (Nintendo Switch, 2026): "phone-style multi-tap on the face buttons and D-pad" [11].
  Each of the eight buttons is its own letter group, so nothing is aimed or held.

### What D9 adds

Not found in this search, which does not prove it is new:

- tap-then-hold DOWN for the bottom row, so all twelve phone keys fit on a D-pad
- chorded and multi-tap on the same keypad, switched by a setting
- a shared test file that defines the method, so others can build compatible versions

## Speed

D9 has no numbers yet. These are the ones to beat, all measured on a stick after little practice:

| Method | Words per minute | Source |
|---|---|---|
| Arcade-style letter dial ("date stamp") | 4.43 | [12] |
| On-screen keyboard, alphabetical | 5.79 | [13] |
| On-screen keyboard, alphabetical | 6.17 | [12] |
| EdgeWrite (drawn letters) | 6.40 | [12] |
| On-screen keyboard, QWERTY | 6.48 | [13] |
| On-screen QWERTY, two sticks | 7.08 | [13] |

The two studies used different people and setups, so compare across them with care. On the Brick,
the fair comparison is PocketJS's own point-and-select keyboard (`@pocketjs/framework/osk`).

## How it is built

Two separate apps with the same screen: the keypad with the aimed key highlighted, the current
mode, and a text box.

| Part | What |
|---|---|
| `d9/cases.txt` | Shared test cases. Both apps must pass all of them |
| `d9/sdl/` | C and SDL2. `screen.h` draws the keypad and reads the controller for the notepad too. 1024x768, text through SDL2_ttf (on the Brick in `/usr/trimui/lib`) |
| `d9/pocket/` | TypeScript and PocketJS, 512x384 at double density |

The typing logic is small, so each app has its own copy, kept apart from drawing so that the tests
run without a screen. Two other ways were considered:

- **One C core for both apps.** No duplicate logic, but PocketJS would need a new native hook while
  its Brick port is still an open pull request.
- **PocketJS first, C later.** Quicker to tune, but the two could not be compared side by side.

A case is one line: mode, input, expected text.

```
# +U holds, -U releases, a bare name presses and releases, a number waits that many ms
chord | +U Y             | "a"
chord | X                | "k"
chord | +U +L Y          | "."
chord | +D -D +D Y       | " "
chord | +D Y -D +D X     | "tu"
multi | +U A A           | "b"
multi | +U A 900 A       | "aa"
multi | +U A -U +U A     | "aa"
```

Build and test, from the repository root (the SDL pak needs Docker running):

```sh
make -C d9/sdl test                                   # shared cases, C core
make -C d9/sdl pak                                    # "d9/sdl/D9 SDL.pak"
adb push "d9/sdl/D9 SDL.pak" /mnt/SDCARD/Tools/tg5040/
.tools/bun-1.4.2/bun-linux-x64/bun test d9/pocket       # shared cases, TypeScript core
d9/pocket/build.sh --deploy                           # "d9/pocket/D9 PocketJS.pak", pushed over adb
```

**Not in the first version:** word prediction, a speed test, and anything for MeshCore.

## Sources

1. Danzeff readme, [copy in doom-dc](https://github.com/nextgeniuspro/doom-dc/blob/7b8022ad6458068d26d4f46c0201aac988d116ea/danzeff/danzeff_readme.txt)
2. Danzeff readme, [copy in PSP-Maps](https://github.com/PSP-Archive/PSP-Maps/blob/4fc9ebfadeb362a0e53ed811b646741938c68770/danzeff_readme.txt)
3. Danzeff source, [copy in PSP-Maps](https://github.com/PSP-Archive/PSP-Maps/blob/4fc9ebfadeb362a0e53ed811b646741938c68770/danzeff.c)
4. Doody's PSP Site, [AFKIM: Instant Messaging on the PSP](http://doodypsp.blogspot.com/2007/09/instant-messaging-on-psp.html), 2007-09-23
5. GameBrew, [PSPsms](https://www.gamebrew.org/wiki/PSPsms)
6. Bluddy, [Help test the new onscreen keyboard!](https://forums.scummvm.org/viewtopic.php?p=54819#p54819), ScummVM forums, 2009-11-22
7. thomasfinstad, [Ctl9](https://github.com/thomasfinstad/ctl9), 2023
8. Ctl9 layout, [`base.json`](https://github.com/thomasfinstad/ctl9/blob/HEAD/internal/app/assets/layouts/alpha-no/base.json)
9. Nvidia, [US 2014/0329593 A1](https://patents.google.com/patent/US20140329593A1/en), filed 2013-05-06
10. Input Labs, [Alphanumeric input](https://website-ek9.pages.dev/blog/alphanumeric_input), 2023-03-27
11. hjalves, [padshell](https://github.com/hjalves/padshell), 2026
12. Wobbrock, Myers, Aung, [Joystick Text Entry with Date Stamp, Selection Keyboard, and EdgeWrite](https://faculty.washington.edu/wobbrock/pubs/chi-04.01.pdf), CHI 2004, 18 subjects
13. Wilson, Agrawala, [Text Entry Using a Dual Joystick Game Controller](https://www.microsoft.com/en-us/research/wp-content/uploads/2016/10/Text-Entry-Using-a-Dual-Joystick-Game-Controller.pdf), CHI 2006, table 1
