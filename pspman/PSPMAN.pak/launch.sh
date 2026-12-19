#!/bin/sh
# Starts PSPMAN (ObsoleteSony's PSP music player) in NextUI's PPSSPP pak.
# PSPMAN lives on that pak's memory stick (ms0:/PSP/GAME/PSPMAN); music goes in
# ms0:/PSP/MUSIC or ms0:/MUSIC, i.e. PSP.pak/PPSSPP/.config/ppsspp/PSP/MUSIC.
PSP_PAK="${SDCARD_PATH:-/mnt/SDCARD}/Emus/tg5040/PSP.pak"
exec "$PSP_PAK/launch.sh" "$PSP_PAK/PPSSPP/.config/ppsspp/PSP/GAME/PSPMAN/EBOOT.PBP"
