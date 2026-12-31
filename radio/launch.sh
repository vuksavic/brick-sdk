#!/bin/sh
# Device launcher: run from the app folder, log everything next to the binary.
cd "$(dirname "$0")"
# The Brick's pad reports as an Xbox 360 controller (GUID below), but SDL's built-in X360 mapping
# puts back/start on b6/b7; on the Brick Select=b9, Start=b10, Menu=b8 (guide). Same GUID = override.
# Face buttons stay SDL/Xbox positional: a = bottom (printed "B"), b = right (printed "A").
export SDL_GAMECONTROLLERCONFIG="0300a3845e0400008e02000014010000,TrimUI Brick,a:b0,b:b1,x:b2,y:b3,back:b9,start:b10,guide:b8,leftshoulder:b4,rightshoulder:b5,lefttrigger:a2,righttrigger:a5,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,platform:Linux,"
PATH="$PWD:$PATH" ./radio /mnt/SDCARD/Radio > log.txt 2>&1
