#!/bin/bash
# PORTMASTER: minicraft.zip, Minicraft.sh
# Minicraft @VERSION@ launcher for the R36S (ArkOS / dArkOS) and other
# PortMaster handhelds.

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}

if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi

if [ ! -f "$controlfolder/control.txt" ]; then
  echo "PortMaster not found. Install it first (see README.txt)." \
    | tee "$(dirname "$0")/minicraft/log.txt"
  sleep 5
  exit 1
fi

source "$controlfolder/control.txt"
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/minicraft"
cd "$GAMEDIR" || exit 1

> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
$ESUDO chmod +x ./minicraft.aarch64

# The game only reads the keyboard: gptokeyb turns the buttons into keys and
# closes it with Select + Start.
$GPTOKEYB "minicraft.aarch64" -c "./minicraft.gptk" &

type pm_platform_helper > /dev/null 2>&1 && pm_platform_helper "$GAMEDIR/minicraft.aarch64"

./minicraft.aarch64

if type pm_finish > /dev/null 2>&1; then
  pm_finish
else
  $ESUDO kill -9 $(pidof gptokeyb)
  $ESUDO systemctl restart oga_events &
  printf "\033c" > /dev/tty0
fi
