#!/usr/bin/env bash
# Raspberry Pi ("santa") version of projector.sh. Runs ON the Pi, which is wired straight to the
# projector over HDMI and plays both the video and its audio. Plays a random santa-*.mp4 each
# time the elf's show ends: the ESP32 publishes "stop" on elf/audio at the end of every show (and
# when one is cut short). Never the same video twice in a row, and it ignores triggers that
# arrive while a video is playing. It doesn't depend on kick-sound.sh or the Mac.
#
# The rest of the time it plays loop-30s.mp4 on repeat. A trigger fades the loop out (150 ms)
# and fades the santa video in (150 ms); when the santa video ends it fades out and the loop
# fades in from black. Click the screen while the loop plays (or press Esc) to quit.
# The playing and fading is done by projector-santa.py, which drives mpv.
#
# Broker settings come from ../secrets.h (MQTT_HOST, MQTT_PORT, MQTT_USER, MQTT_PASSWORD), or
# from environment variables of the same name; TOPIC and TRIGGER_PAYLOAD override what it
# listens for (default: payload "stop" on elf/audio).
#
# Usage:  ./projector-santa.sh        (Ctrl+C to stop)
#         ./projector-santa.sh --now  (also play a video right away, to test)
# Needs:  sudo apt install mpv python3 python3-paho-mqtt
# Over SSH it attaches itself to the desktop session on the Pi's screen (labwc/Wayland).
# Videos are scaled to cover the whole screen, centered (cropped if the aspect ratio differs).

set -euo pipefail

dir="$(cd "$(dirname "$0")" && pwd)"
secrets="$dir/../secrets.h"
topic="${TOPIC:-elf/audio}"
trigger_payload="${TRIGGER_PAYLOAD:-stop}"

log() { echo "[$(date '+%H:%M:%S')] $*"; }

str_define() { sed -nE "s/^#define[[:space:]]+$1[[:space:]]+\"([^\"]*)\".*/\1/p" "$secrets" | head -n1; }
num_define() { sed -nE "s/^#define[[:space:]]+$1[[:space:]]+([0-9]+).*/\1/p" "$secrets" | head -n1; }

python3 -c "import paho.mqtt.client" || { echo "Install python3-paho-mqtt" >&2; exit 1; }
command -v mpv >/dev/null || { echo "mpv not found: sudo apt install mpv" >&2; exit 1; }
[[ -f "$secrets" ]] || { echo "Missing $secrets (copy secrets.example.h and fill it in)" >&2; exit 1; }

shopt -s nullglob
videos=("$dir"/santa-*.mp4)
(( ${#videos[@]} )) || { echo "No santa-*.mp4 files in $dir" >&2; exit 1; }
[[ -f "$dir/loop-30s.mp4" ]] || { echo "Missing $dir/loop-30s.mp4" >&2; exit 1; }

# Use the Pi's desktop session even when started from SSH or a service.
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
export WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-wayland-0}"
[[ -S "$XDG_RUNTIME_DIR/$WAYLAND_DISPLAY" ]] || { echo "No Wayland session at $XDG_RUNTIME_DIR/$WAYLAND_DISPLAY (is the desktop logged in?)" >&2; exit 1; }

host="${MQTT_HOST:-$(str_define MQTT_HOST)}"
port="${MQTT_PORT:-$(num_define MQTT_PORT)}"
user="${MQTT_USER:-$(str_define MQTT_USER)}"
pass="${MQTT_PASSWORD:-$(str_define MQTT_PASSWORD)}"
[[ -n "$host" ]] || { echo "MQTT_HOST not set in $secrets" >&2; exit 1; }

# Credentials stay out of command-line arguments. The player owns MQTT and its Last Will.
export MQTT_HOST="$host" MQTT_PORT="${port:-1883}" MQTT_USER="$user" MQTT_PASSWORD="$pass"
export TOPIC="$topic" TRIGGER_PAYLOAD="$trigger_payload"
log "Starting player on $host:${port:-1883}, ${#videos[@]} video(s)"
exec python3 "$dir/projector-santa.py" "$@" "${videos[@]}"
