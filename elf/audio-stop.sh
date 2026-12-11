#!/usr/bin/env bash
set -euo pipefail

dir="$(cd "$(dirname "$0")" && pwd)"
secrets="$dir/secrets.h"
mqtt_client=mosquitto_pub
source "$dir/mqtt-client.sh"

XDG_CONFIG_HOME="$optdir" mosquitto_pub -h "$host" -p "${port:-1883}" -q 1 -t elf/audio -m stop
