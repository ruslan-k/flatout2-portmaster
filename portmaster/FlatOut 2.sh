#!/bin/bash
# PortMaster launch script: FlatOut 2 (PC), statically recompiled to ARM64 (v2.3.2).
# Adapted for R36S (RK3326, Mali-G31, 640x480) on ArchR (Sway/Wayland + libmali),
# while remaining compatible with ROCKNIX, dArkOS, and Knulli.
#
# Game files live in ports/flatout2/gamedata/:
#   FlatOut2.exe, d3dx9_30.dll, filesystem, data.bfs, langpack.bfs (and zoom_platform.bfs if present)

XDG_DATA_HOME=${XDG_DATA_HOME:-$HOME/.local/share}
if [ -d "/opt/system/Tools/PortMaster/" ]; then
  controlfolder="/opt/system/Tools/PortMaster"
elif [ -d "/opt/tools/PortMaster/" ]; then
  controlfolder="/opt/tools/PortMaster"
elif [ -d "$XDG_DATA_HOME/PortMaster/" ]; then
  controlfolder="$XDG_DATA_HOME/PortMaster"
elif [ -d "/mnt/mmc/MUOS/PortMaster/" ]; then
  controlfolder="/mnt/mmc/MUOS/PortMaster"
elif [ -d "/mnt/sdcard/MUOS/PortMaster/" ]; then
  controlfolder="/mnt/sdcard/MUOS/PortMaster"
else
  controlfolder="/roms/ports/PortMaster"
fi
if [ -f "$controlfolder/control.txt" ]; then
  source "$controlfolder/control.txt"
  [ -f "${controlfolder}/mod_${CFW_NAME}.txt" ] && source "${controlfolder}/mod_${CFW_NAME}.txt"
  type get_controls >/dev/null 2>&1 && get_controls
fi
[ -z "${ESUDO:-}" ] && [ "$(id -u)" != "0" ] && command -v sudo >/dev/null 2>&1 && ESUDO=sudo
[ -z "${CUR_TTY:-}" ] && [ -w /dev/tty1 ] && CUR_TTY=/dev/tty1

SCRIPT_DIR="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
if [ -d "$SCRIPT_DIR/flatout2" ]; then
  GAMEDIR="$SCRIPT_DIR/flatout2"
elif [ -n "${directory:-}" ] && [ -d "/$directory/ports/flatout2" ]; then
  GAMEDIR="/$directory/ports/flatout2"
else
  GAMEDIR="$SCRIPT_DIR/flatout2"
fi
cd "$GAMEDIR" || exit 1

if command -v flock >/dev/null 2>&1; then
  exec 9>"$GAMEDIR/.run.lock"
  flock -n 9 || exit 0
fi

# One log per run (the previous one is kept), flushed to the card every 10 s with a memory reading.
[ -f log.txt ] && mv -f log.txt log.prev.txt
[ -f mem.txt ] && mv -f mem.txt mem.prev.txt
exec > >(tee "$GAMEDIR/log.txt") 2>&1
echo "FlatOut 2 (recompiled), $(date)"
uname -a

findexe() { find "$1" -maxdepth "$2" -type f -iname flatout2.exe 2>/dev/null | head -1; }
EXE=$(findexe gamedata 1)
if [ -z "$EXE" ]; then
  echo "Game files not found: copy the PC game into $GAMEDIR/gamedata/"
  [ -n "${CUR_TTY:-}" ] && printf "\033c\nFlatOut 2: copy the PC game files into\n%s/gamedata/\n" "$GAMEDIR" > "$CUR_TTY"
  sleep 5
  exit 1
fi
if [ -z "$(find gamedata -maxdepth 1 -type f -iname d3dx9_30.dll | head -1)" ]; then
  echo "d3dx9_30.dll not found in $GAMEDIR/gamedata/"
  [ -n "${CUR_TTY:-}" ] && printf "\033c\nFlatOut 2: d3dx9_30.dll is missing.\n" > "$CUR_TTY"
  sleep 6
  exit 1
fi
mkdir -p gamedata/Savegame

# Per console: video driver, render size and frame rate limit.
MODEL="$(grep -m1 '^Hardware' /proc/cpuinfo 2>/dev/null; tr '\000' ' ' < /proc/device-tree/model 2>/dev/null; tr '\000' ' ' < /proc/device-tree/compatible 2>/dev/null) ${DEVICE_NAME:-}"
echo "Console: $MODEL"
KMS_VT=0
has_wayland() {
  W_DIR="${XDG_RUNTIME_DIR:-/var/run/0-runtime-dir}"
  [ -d "$W_DIR" ] || W_DIR="/run/0-runtime-dir"
  W_SOCK="${WAYLAND_DISPLAY:-wayland-1}"
  [ -S "$W_DIR/$W_SOCK" ] || { W_SOCK=wayland-0; [ -S "$W_DIR/$W_SOCK" ]; } || return 1
  export XDG_RUNTIME_DIR="$W_DIR" WAYLAND_DISPLAY="$W_SOCK"
}

case "$MODEL" in
  *R36S*|*r36s*)
    DEFAULT_RENDER=640x480
    DEFAULT_CAP=30
    if has_wayland; then
      DEFAULT_DRIVER=wayland
      export SWAYSOCK="${SWAYSOCK:-$XDG_RUNTIME_DIR/sway-ipc.0.sock}"
      export MALI_DEFAULT_DISPLAY="${MALI_DEFAULT_DISPLAY:-wayland}"
      export MALI_WAYLAND_AFBC="${MALI_WAYLAND_AFBC:-0}"
      export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-pulseaudio}"
      export PULSE_LATENCY_MSEC="${PULSE_LATENCY_MSEC:-60}"
    else
      DEFAULT_DRIVER=KMSDRM
      KMS_VT=1
      export SDL_AUDIODRIVER="${SDL_AUDIODRIVER:-alsa}"
      export ALSOFT_DRIVERS="${ALSOFT_DRIVERS:-alsa}"
      export SDL_VIDEO_GL_DRIVER="${SDL_VIDEO_GL_DRIVER:-libGLESv2.so}"
      export SDL_VIDEO_EGL_DRIVER="${SDL_VIDEO_EGL_DRIVER:-libEGL.so}"
    fi
    export FO2_SWAP_ABXY="${FO2_SWAP_ABXY:-1}"
    export FO2_VIDEO_THREADS="${FO2_VIDEO_THREADS:-3}"
    export FO2_VIDEO_FAST="${FO2_VIDEO_FAST:-1}"
    export FO2_AUDIO_DELAY_MS="${FO2_AUDIO_DELAY_MS:-50}"
    ;;
  *Pixel2*)
    DEFAULT_RENDER=640x480; DEFAULT_CAP=30
    if has_wayland; then
      DEFAULT_DRIVER=wayland
      export FO2_SWAP_ABXY="${FO2_SWAP_ABXY:-1}"
    else
      DEFAULT_DRIVER=KMSDRM
    fi
    export FO2_VIDEO_THREADS="${FO2_VIDEO_THREADS:-3}" FO2_VIDEO_FAST="${FO2_VIDEO_FAST:-1}"
    ;;
  *RG351*)
    DEFAULT_DRIVER=KMSDRM; DEFAULT_RENDER=480x320; DEFAULT_CAP=30
    case "$MODEL" in *RG351MP*|*RG351V*) DEFAULT_RENDER=640x480 ;; esac
    export FO2_SWAP_ABXY="${FO2_SWAP_ABXY:-1}"
    export FO2_VIDEO_THREADS="${FO2_VIDEO_THREADS:-3}" FO2_VIDEO_FAST="${FO2_VIDEO_FAST:-1}"
    ;;
  *RG34XX*)
    DEFAULT_RENDER=648x432; DEFAULT_CAP=60
    if has_wayland; then DEFAULT_DRIVER=wayland; else DEFAULT_DRIVER=mali; fi
    ;;
  *)
    DEFAULT_DRIVER=""; [ -e /dev/dri/card0 ] || DEFAULT_DRIVER=mali
    DEFAULT_RENDER=640x480; DEFAULT_CAP=30
    export FO2_VIDEO_THREADS="${FO2_VIDEO_THREADS:-3}" FO2_VIDEO_FAST="${FO2_VIDEO_FAST:-1}"
    ;;
esac

case "$(basename "$0")" in
  *Unlock*)   DEFAULT_CAP=60 ;;
  *"30 FPS"*) DEFAULT_CAP=30 ;;
esac

wsys() { echo "$2" | ${ESUDO:-} tee "$1" >/dev/null 2>&1; }

[ -n "${SDL_VIDEODRIVER:-$DEFAULT_DRIVER}" ] && export SDL_VIDEODRIVER="${SDL_VIDEODRIVER:-$DEFAULT_DRIVER}"
echo "Video driver: ${SDL_VIDEODRIVER:-SDL default}"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/var/run}"
if [ -n "${sdl_controllerconfig:-}" ]; then
  export SDL_GAMECONTROLLERCONFIG="$sdl_controllerconfig"
fi
if [ -z "${SDL_GAMECONTROLLERCONFIG_FILE:-}" ] && [ -f "$controlfolder/gamecontrollerdb.txt" ]; then
  export SDL_GAMECONTROLLERCONFIG_FILE="$controlfolder/gamecontrollerdb.txt"
fi
export NFSU2_SHOW_FPS="${FO2_SHOW_FPS:-0}"
export FO2_RENDER="${FO2_RENDER:-$DEFAULT_RENDER}"
export FO2_UPDATE_CHECK="${FO2_UPDATE_CHECK:-0}"

# fo2.env next to the binary: optional VAR=value lines (# comments)
if [ -f fo2.env ]; then
  while IFS= read -r line || [ -n "$line" ]; do
    line="${line%%#*}"; line="$(echo "$line" | tr -d '\r' | sed 's/^ *//;s/ *$//')"
    case "$line" in *=*) export "$line";; esac
  done < fo2.env
fi

# Keep Savegame/device.cfg display mode synced to FO2_RENDER so auto-config doesn't reset visuals.
DEVICE="$GAMEDIR/gamedata/Savegame/device.cfg"
putdw() {
  printf "$(printf '\\x%02x\\x%02x\\x%02x\\x%02x' $(($2 & 255)) $((($2 >> 8) & 255)) $((($2 >> 16) & 255)) $((($2 >> 24) & 255)))" \
    | dd of="$DEVICE" bs=1 seek="$1" conv=notrunc status=none
}
RW=${FO2_RENDER%x*}; RH=${FO2_RENDER#*x}
if [ -f "$DEVICE" ] && [ "$(wc -c < "$DEVICE" | tr -d " ")" -ge 132 ] && [ "$RW" -gt 0 ] 2>/dev/null && [ "$RH" -gt 0 ] 2>/dev/null; then
  putdw 120 "$RW" && putdw 124 "$RH" && putdw 128 32 && echo "device.cfg: display mode set to ${RW}x${RH}"
fi

# Lowest visual settings for RK3326/Mali-G31 (set FO2_KEEP_SETTINGS=1 in fo2.env to preserve custom menu changes).
OPTIONS="$GAMEDIR/gamedata/Savegame/options.cfg"
if [ "${FO2_KEEP_SETTINGS:-0}" != "1" ] && [ -f "$OPTIONS" ]; then
  sed -i -e 's/^\(Settings\.Visual\.TextureQuality = \)[0-9]*/\10/' \
         -e 's/^\(Settings\.Visual\.TrackDetail = \)[0-9]*/\10/' \
         -e 's/^\(Settings\.Visual\.Visibility = \)[0-9]*/\10/' \
         -e 's/^\(Settings\.Visual\.PS2MotionBlurIngame = \)[0-9]*/\10/' \
         -e 's/^\(Settings\.Visual\.SunFlare = \)[A-Z]*/\1FALSE/' "$OPTIONS"
fi

# Native gamepad (v2.0+): analog steering on left stick X axis, progressive d-pad fallback.
PAD_GUID=444956444950000000000000028e045e
if [ "${FO2_DIRECTINPUT_PAD:-1}" != "0" ] && [ -f "$OPTIONS" ]; then
  sed -i -e 's/^\(Settings\.Control\.Controller *= *\)[0-9]*/\11/' \
         -e "s/^\(Settings\.Control\.ControllerGuid *= *\).*/\1\"$PAD_GUID\"/" "$OPTIONS"
  BINDINGS="$GAMEDIR/gamedata/Savegame/am$PAD_GUID.dat"
  if [ -f "$GAMEDIR/pad/am$PAD_GUID.dat" ] && [ ! -f "$GAMEDIR/gamedata/Savegame/.pad_bindings_v1" ]; then
    [ -f "$BINDINGS" ] && cp -f "$BINDINGS" "$BINDINGS.before-2.0"
    cp -f "$GAMEDIR/pad/am$PAD_GUID.dat" "$BINDINGS" && touch "$GAMEDIR/gamedata/Savegame/.pad_bindings_v1"
  fi
elif [ -f "$OPTIONS" ]; then
  sed -i 's/^\(Settings\.Control\.Controller *= *\)[0-9]*/\10/' "$OPTIONS"
fi

# Boost GPU, DMC (RAM bus) & CPU clocks while running, restore on exit.
CLOCK_STATE=""
for dev in /sys/class/devfreq/*; do
  gov="$dev/governor"; [ -f "$gov" ] || continue
  if [ -f "$dev/max_freq" ] && [ -f "$dev/available_frequencies" ]; then
    top=$(tr ' ' '\n' < "$dev/available_frequencies" | sort -n | tail -1)
    oldmax=$(cat "$dev/max_freq" 2>/dev/null)
    if [ -n "$top" ] && [ -n "$oldmax" ] && [ "$top" -gt "$oldmax" ] 2>/dev/null; then
      wsys "$dev/max_freq" "$top" && CLOCK_STATE="$CLOCK_STATE $dev/max_freq=$oldmax"
    fi
  fi
  old=$(cat "$gov" 2>/dev/null)
  if grep -qw performance "$dev/available_governors" 2>/dev/null && wsys "$gov" performance; then
    CLOCK_STATE="$CLOCK_STATE $gov=$old"
  elif [ -f "$dev/min_freq" ] && [ -f "$dev/available_frequencies" ]; then
    top=$(tr ' ' '\n' < "$dev/available_frequencies" | sort -n | tail -1)
    oldmin=$(cat "$dev/min_freq")
    [ -n "$top" ] && wsys "$dev/min_freq" "$top" && CLOCK_STATE="$CLOCK_STATE $dev/min_freq=$oldmin"
  fi
done
if [ "${FO2_CPU_BOOST:-1}" != "0" ]; then
  for pol in /sys/devices/system/cpu/cpufreq/policy*; do
    [ -f "$pol/scaling_max_freq" ] || continue
    hw=$(cat "$pol/cpuinfo_max_freq")
    CLOCK_STATE="$CLOCK_STATE $pol/scaling_max_freq=$(cat "$pol/scaling_max_freq") $pol/scaling_governor=$(cat "$pol/scaling_governor")"
    wsys "$pol/scaling_max_freq" "$hw"
    wsys "$pol/scaling_governor" performance
  done
fi
for pol in /sys/devices/system/cpu/cpufreq/policy*; do
  [ -f "$pol/scaling_cur_freq" ] && echo "CPU ${pol##*/}: $(cat "$pol/scaling_governor") $(( $(cat "$pol/scaling_cur_freq") / 1000 )) MHz (max $(( $(cat "$pol/scaling_max_freq") / 1000 )), hardware $(( $(cat "$pol/cpuinfo_max_freq") / 1000 )))"
done
for dev in /sys/class/devfreq/*; do
  [ -f "$dev/cur_freq" ] && echo "devfreq ${dev##*/}: $(cat "$dev/governor" 2>/dev/null) $(( $(cat "$dev/cur_freq") / 1000000 )) MHz (min $(( $(cat "$dev/min_freq") / 1000000 )), max $(( $(cat "$dev/max_freq") / 1000000 )))"
done

(
  while sleep 10; do
    { date +%T; free -m | sed -n 2,3p; } >> "$GAMEDIR/mem.txt"
    sync
  done
) &
WATCH_PID=$!

VT_STATE=""
WIFI_STATE=""
FS_PID=""
cleanup() {
  kill "$WATCH_PID" 2>/dev/null || true
  [ -n "$FS_PID" ] && kill "$FS_PID" 2>/dev/null || true
  for entry in $CLOCK_STATE; do wsys "${entry%%=*}" "${entry#*=}"; done
  for entry in $VT_STATE; do wsys "${entry%%=*}" "${entry#*=}"; done
  [ "$KMS_VT" = "1" ] && [ -w "${CUR_TTY:-}" ] && printf '\033c\033[?25h' > "$CUR_TTY"
  for ifc in $WIFI_STATE; do ${ESUDO:-} iw dev "$ifc" set power_save on 2>/dev/null; done
  type pm_finish >/dev/null 2>&1 && pm_finish
  sync
}
if [ "${FO2_LAN:-1}" != "0" ] && [ "${FO2_WIFI_AWAKE:-1}" != "0" ]; then
  for dev in /sys/class/net/wlan*; do
    [ -e "$dev" ] || continue; ifc=${dev##*/}
    if command -v iw >/dev/null 2>&1; then
      ps=$(iw dev "$ifc" get power_save 2>/dev/null | awk '{print $NF}')
      [ "$ps" = "on" ] && ${ESUDO:-} iw dev "$ifc" set power_save off 2>/dev/null && WIFI_STATE="$WIFI_STATE $ifc"
    fi
  done
  for prm in /sys/module/*/parameters/rtw_power_mgnt; do
    [ -e "$prm" ] || continue; old=$(cat "$prm")
    [ "$old" != "0" ] && wsys "$prm" 0 && CLOCK_STATE="$CLOCK_STATE $prm=$old"
  done
fi
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

if [ "$KMS_VT" = "1" ] && [ "${FO2_KMS_VT:-1}" != "0" ]; then
  [ -w "${CUR_TTY:-}" ] && printf '\033c\033[?25l' > "$CUR_TTY"
  for bind in /sys/class/vtconsole/vtcon*/bind; do
    [ -r "$bind" ] || continue
    oldbind=$(cat "$bind")
    wsys "$bind" 0 && VT_STATE="$VT_STATE $bind=$oldbind"
  done
  [ -r "${CUR_TTY:-}" ] && exec < "$CUR_TTY"
fi

chmod +x ./fo2.aarch64
type pm_platform_helper >/dev/null 2>&1 && pm_platform_helper "$GAMEDIR/fo2.aarch64" >/dev/null

# Ensure fullscreen & focus on Sway even if launched outside PortMaster helper
if [ -n "${WAYLAND_DISPLAY:-}" ] && command -v swaymsg >/dev/null 2>&1; then
  (
    for _ in $(seq 1 60); do
      if swaymsg -t get_tree 2>/dev/null | grep -q '"app_id": "fo2.aarch64"'; then
        swaymsg '[app_id="archr-launcher"] fullscreen disable; [app_id="fo2.aarch64"] focus, fullscreen enable' >/dev/null 2>&1
        break
      fi
      sleep 0.3
    done
  ) &
  FS_PID=$!
fi

if [ "${FO2_D3D9_OPT:-1}" != "0" ] && [ -f "$GAMEDIR/libfo2_d3d9opt.so" ]; then
  LD_PRELOAD="$GAMEDIR/libfo2_d3d9opt.so${LD_PRELOAD:+:$LD_PRELOAD}" ./fo2.aarch64 --cap="${FO2_CAP:-$DEFAULT_CAP}"
else
  ./fo2.aarch64 --cap="${FO2_CAP:-$DEFAULT_CAP}"
fi
RC=$?
echo "exit code $RC"
exit $RC
