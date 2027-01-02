# MeshCore case

![The module on a Brick Hammer, from behind and from the front](img/pair.jpg)

Holds a Heltec V3 behind the Brick's screen, plugged into the USB-C host port between the shoulder buttons. It slides on from
above, and a frame around the screen holds it. It prints in two parts, `shell.stl` and `back.stl`.

The frame's left side (seen from the front) has a window around the volume keys, so they still work. The right side ends just
above the slider. In front of the slider and the power key only a low rim goes on, and holds the Brick's edge.
A slot along the top lets the light bar shine through. The Heltec's display faces away from you, on the back.

The look follows the Brick Hammer: the same width, the grip's corner radius and its fine grooves. The lower edge is one 45 degree
bevel that starts level with the grip, so index fingers have room above the shoulder buttons. The dimple is the Heltec's PRG
button, the pinhole is RST.

![The back up close: the Heltec's display, the PRG button, the neck down to the USB-C port and the window for the volume keys](img/close.jpg)

The pictures are renders, not photos. They use pocketforge-os/platform's model of the plastic Brick (MIT), resized to the Hammer.

Not printed yet.

## Fit

The sizes in `case.py` are from a Brick Hammer measured with a ruler, so they are right to about 0.5 mm:

| What | In `case.py` | Now |
|---|---|---|
| Middle of the host port to the back behind the screen | `PORT_TO_BACK` | 4.0 mm, with 0.15 mm of room each way |
| Width behind the screen, without the keys | `BRICK_W` | 72.0 mm (measured 71 to 72) |
| Thickness behind the screen | `BRICK_D` | 12.0 mm (measured 11.5 to 12) |
| The port's rim to the top edge | `BRICK_TOP` | 45.0 mm |
| Top edge to the bottom edge of the glass | `GLASS` | 57.0 mm |

Print `fit.stl` first. It is a slice of the frame, 1.2 cm3, lying flat. Slide it over the Brick's top edge, with the
half-round screw hole at the back and the inner groove on the volume keys' side. It should go on without
force and not rattle much. If it is too tight or too loose, change `BRICK_W` or `BRICK_D` and run `case.py` again. Then print `back.stl` and check that the screen and the keys are free.

## Parts

| Qty | Part | Where | Notes |
|---|---|---|---|
| 1 | Heltec WiFi LoRa 32 V3 | [Heltec](https://heltec.org/project/wifi-lora-32-v3/) | The version for your band: 863 to 928 MHz. Not the V4: it has no CP2102, and the case is measured for the V3. Without the pin headers soldered in: they don't fit |
| 2 | USB-C plug, bare, on a small solder board marked V, D-, D+, G | [AliExpress](https://www.aliexpress.com/item/1005008350339216.html), option 5.1K, or [Mikroprinc 067566](https://www.mikroprinc.com/sr/proizvod/usb-cm-za-kabl) | One for the Brick, one for the Heltec. The Brick's needs 5.1k between CC and G. Mikroprinc doesn't list the resistor's value: measure it |
| 4 | Thin wire, 28 or 30 AWG, 6 cm | [AliExpress](https://www.aliexpress.com/item/1005001590476043.html) | Or the four wires from inside an old USB cable, without its jacket |
| 1 | U.FL (IPEX1) to SMA female bulkhead pigtail | [AliExpress](https://www.aliexpress.com/item/1005006825418247.html), option SMA female, 10 cm | 1.13 mm cable, 8 mm hex, with nut and washer. Not RP-SMA |
| 1 | LoRa antenna, SMA male | [Ebyte TX868-JZ-5](https://www.cdebyte.com/products/TX868-JZ-5), sold in [their AliExpress store](https://cdebyte.aliexpress.com/store/2077046) | 868 MHz, 5 cm long, 9 mm thick. For your radio's band, 868 or 915 MHz. Not RP-SMA: it screws on but has no contact |
| 5 | Screw, M2 x 8, countersunk, hex socket (1.3 mm key) | [AliExpress](https://www.aliexpress.com/item/1005008836814588.html), option M2 x 8 | They cut their own thread |
| 1 | Foam tape, 1 mm (optional) | Any | On the back plate, if the module rattles |
| ~30 g | PETG, supports included | Any | PLA is more likely to snap at the frame |

Links from 2026-12-31. The AliExpress options come from titles and photos, so check them on the page before you order.

Tools: soldering iron and thin solder, multimeter, 8 mm spanner, 1.3 mm hex key or driver, calipers, side cutters, epoxy or hot glue.

The link has to end in the board's own USB-C socket. The USB pins on the header (GPIO19 and 20) go around the CP2102 serial
chip, and the Brick's kernel has no driver for that (`cdc_acm`).

## Printing

0.4 mm nozzle, 0.2 mm layers, 4 walls. Shell: front face down, no supports. Back: flat, frame up, with supports from the build
plate only, under the lower half of the bezel. Clean its inside well after removing them: it slides over the glass. Then snip the two
thin posts out of the light bar's slot: they only hold its edge up while it prints.

## Assembly

![The shell with the antenna, the Heltec with its cable and plug, and the back with the frame](img/parts.jpg)

Update the firmware first. Once the case is closed, a computer only reaches the board through the plug in the neck, with an adapter
that has a USB-C socket.

1. Solder the wires between the two plugs: V to V, G to G, D+ to D+, D- to D-. Check for shorts between V and G with a multimeter,
   then test it with the board and the Brick before going on. Measure the plugs too: the pocket in the neck is 8 mm long
   (`PLUG_Y0`, `PLUG_Y1`).
2. Lay the shell face down. Put the SMA socket through its hole from inside and tighten the nut outside.
3. Press the pigtail onto the board's U.FL socket, straight down. Plug the other USB plug into the board.
4. Lower the board in, display down: the antenna end goes under its ledge first, then the USB end drops in. The pigtail runs
   along the edge of the display.
5. Lay the Brick's plug into the neck and fix it with a drop of epoxy or hot glue. The wires run up from it, turn along the
   board's lower edge, behind the board, and bend up to the Heltec's plug.
6. Put the back on and drive the five screws in. The bezel is in the way of the one on the volume side, so tilt the key a little there.
   That is why the screws have a hex socket. The heads must not stand out.
7. Screw the antenna on **before** the board gets power. Sending without one can damage the radio.
8. Slide the module down onto the Brick until the plug is home. To take it off, push it up by the neck, not by the antenna.

## Changing it

`case.py` holds every measurement. Open it in Blender's Scripting tab and run it: it rebuilds the parts, slides them onto the
Brick, stops if anything touches, and writes the STLs.

`ref/` is not in git. It holds the scene and the models `case.py` checks against:

- Heltec's own [board model](https://resource.heltec.cn/download/WiFi_LoRa_32_V3/3D) (V3.7, converted to glTF). It has no
  display, so `case.py` adds one from the datasheet.
- The Brick from [pocketforge-os/platform](https://github.com/pocketforge-os/platform/tree/main/device-models/trimui-brick)
  (MIT), exported from OpenSCAD.

The USB plug's pocket has the measurements of the
[TrimUI Brick Teensy Slim Case](https://makerworld.com/en/models/1426781-trimui-brick-teensy-slim-case).
