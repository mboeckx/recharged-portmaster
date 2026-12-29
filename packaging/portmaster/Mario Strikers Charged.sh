#!/bin/bash
# PortMaster: Mario Strikers Charged (Recharged) on RK3326 handhelds with Mesa.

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

source "$controlfolder/control.txt"
[ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
get_controls

GAMEDIR="/$directory/ports/strikerscharged"
cd "$GAMEDIR" || exit 1
> "$GAMEDIR/log.txt" && exec > >(tee "$GAMEDIR/log.txt") 2>&1

if ! find -L "$GAMEDIR/game" -maxdepth 1 -type f ! -name "._*" \( -iname "*.iso" -o -iname "*.wbfs" -o -iname "*.rvz" \) 2>/dev/null | grep -q . \
    && ! grep -Eq "^[[:space:]]*disc[[:space:]]*=[[:space:]]*[^[:space:]]" "$GAMEDIR/recharged.ini" 2>/dev/null; then
  message="Copy your own Mario Strikers Charged disc image (ISO, WBFS or RVZ) to ports/strikerscharged/game/."
  echo "$message"
  type pm_message >/dev/null 2>&1 && pm_message "$message" && sleep 8
  pm_finish
  exit 1
fi

$ESUDO chmod +x "$GAMEDIR/recharged"

# Fewer malloc arenas: every thread's own costs memory on a 1 GB device.
export MALLOC_ARENA_MAX=2

# The driver's compiled shaders stay with the port, also where HOME is not kept.
export MESA_SHADER_CACHE_DIR="$GAMEDIR/cache"
mkdir -p "$MESA_SHADER_CACHE_DIR"

# A line on speed and memory in log.txt every 10 seconds.
export RECHARGED_GLES_STATS=10
grep -E "^(MemTotal|MemAvailable|SwapTotal|SwapFree)" /proc/meminfo

# The system's own mapping stands where the firmware gives none.
[ -n "$sdl_controllerconfig" ] && export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"

for governor in /sys/devices/system/cpu/cpufreq/policy*/scaling_governor /sys/class/devfreq/*gpu*/governor; do
  [ -f "$governor" ] && echo performance | $ESUDO tee "$governor" >/dev/null 2>&1
done

# Only closes the port (SELECT+START); the game reads the pad itself.
$GPTOKEYB "recharged" -c "$GAMEDIR/recharged.gptk" &
pm_platform_helper "$GAMEDIR/recharged"
"$GAMEDIR/recharged"
echo "recharged ended with code $?"

pm_finish
