# Shared setup for the Bash MQTT shortcuts. Caller sets secrets and mqtt_client.
# Read a #define from secrets.h: quoted string or plain number.
str_define() { sed -nE "s/^#define[[:space:]]+$1[[:space:]]+\"([^\"]*)\".*/\1/p" "$secrets" | head -n1; }
num_define() { sed -nE "s/^#define[[:space:]]+$1[[:space:]]+([0-9]+).*/\1/p" "$secrets" | head -n1; }

command -v "$mqtt_client" >/dev/null || { echo "$mqtt_client not found: brew install mosquitto" >&2; exit 1; }
[[ -f "$secrets" ]] || { echo "Missing $secrets (copy secrets.example.h and fill it in)" >&2; exit 1; }

host="${MQTT_HOST:-$(str_define MQTT_HOST)}"
port="${MQTT_PORT:-$(num_define MQTT_PORT)}"
user="${MQTT_USER:-$(str_define MQTT_USER)}"
pass="${MQTT_PASSWORD:-$(str_define MQTT_PASSWORD)}"
[[ -n "$host" ]] || { echo "MQTT_HOST not set in $secrets" >&2; exit 1; }

# Private options file for $mqtt_client (read from $XDG_CONFIG_HOME/$mqtt_client).
optdir="$(mktemp -d "${TMPDIR:-/tmp}/elf-mqtt.XXXXXX")"
chmod 700 "$optdir"
trap 'rm -rf "$optdir"' EXIT
: > "$optdir/$mqtt_client"
chmod 600 "$optdir/$mqtt_client"
if [[ -n "$user" ]]; then
  printf -- '-u %s\n-P %s\n' "$user" "$pass" > "$optdir/$mqtt_client"
fi
