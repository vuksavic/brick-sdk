#!/bin/sh
# Device launcher: run from the app folder, log everything next to the binary.
cd "$(dirname "$0")"
# The Brick's pad reports as an Xbox 360 controller (GUID below), but SDL's built-in X360 mapping
# puts back/start on b6/b7; on the Brick Select=b9, Start=b10, Menu=b8 (guide). Same GUID = override.
# Face buttons stay SDL/Xbox positional: a = bottom (printed "B"), b = right (printed "A").
export SDL_GAMECONTROLLERCONFIG="0300a3845e0400008e02000014010000,TrimUI Brick,a:b0,b:b1,x:b2,y:b3,back:b9,start:b10,guide:b8,leftshoulder:b4,rightshoulder:b5,lefttrigger:a2,righttrigger:a5,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,dpright:h0.2,platform:Linux,"
export HOME=/root PATH="$PWD/bin:$PATH" TERM=xterm-256color COLORTERM=truecolor PS1='\w \$ '
export LANG=C.UTF-8 LOCPATH="$PWD/share/locale" TERMINFO_DIRS="/usr/share/terminfo:$PWD/share/terminfo"
SETTINGS="${USERDATA_PATH:-/mnt/SDCARD/.userdata/tg5040}/Terminal"
mkdir -p "$SETTINGS"
# btop takes its disks from /etc/fstab, which the Brick doesn't have
[ -e /root/.config/btop/btop.conf ] || { mkdir -p /root/.config/btop && echo 'use_fstab = false' > /root/.config/btop/btop.conf; }
# The agent holds unlocked keys in memory, and goes when the app does.
ssh-agent ./terminal "$SETTINGS" /root/.ssh /mnt/SDCARD/Keys > log.txt 2>&1
