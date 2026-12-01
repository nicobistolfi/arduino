#!/usr/bin/env bash
# Live view of the elf's MQTT events: every message on elf/#, with a timestamp.
#
# Broker settings are read from secrets.h next to this script (MQTT_HOST, MQTT_PORT,
# MQTT_USER, MQTT_PASSWORD). Any of them can be overridden with an environment variable
# of the same name. The login goes to mosquitto_sub through a private options file, not the
# command line, where `ps` would show the password.
#
# Usage:  ./mqtt-monitor.sh [-n] [topic-filter ...]     (Ctrl+C to stop)
#   -n   hide the retained messages the broker replays at connect (they are old state, not events)
#   default topic filter: elf/#     e.g.  ./mqtt-monitor.sh elf/state elf/kick
# If the connection drops, it reconnects every 5 s.
# Needs:  brew install mosquitto

set -euo pipefail

dir="$(cd "$(dirname "$0")" && pwd)"
secrets="$dir/secrets.h"

no_retained=()
if [[ "${1:-}" == "-n" ]]; then
  no_retained=(-R)
  shift
fi
topics=("$@")
[[ ${#topics[@]} -gt 0 ]] || topics=('elf/#')

# Read a #define from secrets.h: quoted string or plain number.
str_define() { sed -nE "s/^#define[[:space:]]+$1[[:space:]]+\"([^\"]*)\".*/\1/p" "$secrets" | head -n1; }
num_define() { sed -nE "s/^#define[[:space:]]+$1[[:space:]]+([0-9]+).*/\1/p" "$secrets" | head -n1; }

command -v mosquitto_sub >/dev/null || { echo "mosquitto_sub not found: brew install mosquitto" >&2; exit 1; }
[[ -f "$secrets" ]] || { echo "Missing $secrets (copy secrets.example.h and fill it in)" >&2; exit 1; }

host="${MQTT_HOST:-$(str_define MQTT_HOST)}"
port="${MQTT_PORT:-$(num_define MQTT_PORT)}"
user="${MQTT_USER:-$(str_define MQTT_USER)}"
pass="${MQTT_PASSWORD:-$(str_define MQTT_PASSWORD)}"
[[ -n "$host" ]] || { echo "MQTT_HOST not set in $secrets" >&2; exit 1; }

# Private options file for mosquitto_sub (read from $XDG_CONFIG_HOME/mosquitto_sub).
optdir="$(mktemp -d "${TMPDIR:-/tmp}/elf-monitor.XXXXXX")"
chmod 700 "$optdir"
trap 'rm -rf "$optdir"' EXIT
: > "$optdir/mosquitto_sub"
chmod 600 "$optdir/mosquitto_sub"
if [[ -n "$user" ]]; then
  printf -- '-u %s\n-P %s\n' "$user" "$pass" > "$optdir/mosquitto_sub"
fi

sub_args=(-h "$host" -p "${port:-1883}" -q 1 -i "elf-monitor-$$")
for t in "${topics[@]}"; do sub_args+=(-t "$t"); done

log() { printf '[%s] %s\n' "$(date '+%H:%M:%S')" "$*"; }

log "Monitoring ${topics[*]} on $host:${port:-1883} (Ctrl+C to stop)"
while true; do
  # %t topic, %p payload, %r retain flag (1 = replayed by the broker, 0 = live)
  if XDG_CONFIG_HOME="$optdir" mosquitto_sub "${sub_args[@]}" ${no_retained[@]+"${no_retained[@]}"} \
      -F '%r|%t|%p' | while IFS='|' read -r retained topic payload; do
        if [[ "$retained" == "1" ]]; then
          printf '[%s] %-22s %s  (retained)\n' "$(date '+%H:%M:%S')" "$topic" "$payload"
        else
          printf '[%s] %-22s %s\n' "$(date '+%H:%M:%S')" "$topic" "$payload"
        fi
      done; then
    :
  fi
  log "Connection lost, reconnecting in 5 s"
  sleep 5
done
