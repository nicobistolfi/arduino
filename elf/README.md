# elf

A motion-triggered show. When the HC-SR501 PIR sensor detects motion, a 12V LED spotlight (switched by an IRLB8721 MOSFET on GPIO26) turns on. 0.5 seconds later, an elf animatronic starts kicking and the DFPlayer Mini starts playing the show track through its speaker. When the sound ends, the legs stop and the light goes off at the same moment. Then motion is ignored until the 5-second cooldown has elapsed, the projector confirms its idle loop is ready, and the PIR reads low before fresh motion. Every step prints to the serial monitor at 115200 baud with a timestamp.

Runs on **two ESP32 Dev Modules** (30-pin, CP2102 USB) linked by ESP-NOW: this **main board** (initiator: PIR, spotlight, sound, MQTT, the show clock) and the **legs board** in [`../elf-legs`](../elf-legs/README.md) (responder: the relay that makes the elf kick). See [Two-board setup](#two-board-setup). It was first built on an ELEGOO UNO R3.

The three LEDs stand in for a 12V spotlight in the final build. The elf kicks while a relay holds down its *try me* button. Mac audio playback is an optional test of the MQTT cues.

## Hardware

- ESP32 Dev Module (30-pin, CP2102 USB)
- Separate supply for the LEDs, such as the kit's 9V adapter on a barrel-jack breadboard adapter, or a 9V battery

From the [ELEGOO UNO R3 Most Complete Starter Kit](https://www.elegoo.com/):

- HC-SR501 PIR motion sensor
- PN2222 transistor
- Resistors: 1 kΩ, 10 kΩ, 3 × 330 Ω
- 3 LEDs
- A second ESP32 for the legs, with its own PN2222, 5V relay and USB supply (see [`../elf-legs`](../elf-legs/README.md))
- Elf animatronic with a momentary *try me* button
- DFPlayer Mini (MP3-TF-16P V3.0 clone), a microSD card (FAT32) and a small speaker (3 W max)
- Breadboard and jumper wires

## Wiring

**PIR sensor**

| HC-SR501 pin | ESP32 pin |
|---|---|
| VCC | VIN (5V from USB) |
| OUT | GPIO27 (D27) |
| GND | GND |

The sensor runs on 5V, but its OUT signal is 3.3V, which is safe for the ESP32.

Set the PIR jumper to `H` and turn the time-delay knob to its minimum, fully counter-clockwise. The code controls how long the light stays on.

**Light driver** (low-side switch)

- LED supply (+) → bottom (+) breadboard rail. This is the **9V rail**.
- LED supply (−) → bottom (−) rail. Connect ESP32 `GND` to the same rail; the grounds must be shared.
- PN2222, flat side facing you, pins **E · B · C** from left to right. Emitter → (−) rail.
- `GPIO26` (D26) → 1 kΩ → base. Add a 10 kΩ resistor from the base to the (−) rail, which keeps the LEDs off while the board boots.
- Three branches: 9V rail → 330 Ω → LED long leg. Connect all three LED short legs to the collector.

The ESP32 has no barrel jack, and its `VIN` pin only carries about 5V from USB, so the LEDs need their own supply. Never let the 9V rail touch any ESP32 pin: ESP32 pins are 3.3V and are damaged by anything higher. Only the transistor connects the two, plus the shared GND.

In the final build, a 12V supply replaces the 9V LED supply, and its (−) joins the same GND rail.

**Elf relay (moved to the legs board)**

The relay across the elf's *try me* button is no longer on this board. It lives on the legs ESP32 (`GPIO25` there), which this board commands over ESP-NOW. Wiring and the kick cycle are in [`../elf-legs/README.md`](../elf-legs/README.md). `GPIO25` is free here.

**DFPlayer Mini**

| DFPlayer pin | ESP32 pin |
|---|---|
| VCC | VIN (5V) |
| GND | GND |
| RX | 1 kΩ → GPIO17 (UART2 TX) |
| TX | GPIO16 (UART2 RX) |
| BUSY | GPIO4 (LOW while playing) |
| SPK_1 / SPK_2 | Speaker |

GPIO4 has the internal pull-up on, so an unconnected BUSY wire reads as "idle".

**SD card:** FAT32, files in the root folder, named `0001.mp3`, `0002.mp3`, and so on. The DFPlayer plays "track *n*" as the *n*-th file *copied* to the card, not by file name. Start from an empty card and copy the files one at a time, in order. Current tracks:

| Track | File | Sound |
|---|---|---|
| 1 | `0001.mp3` | Elf intro, the same sound as `001.mp3` (14.3 s) |

## Behavior

### The show

Every show runs on one clock, starting when the light begins to turn on (t = 0):

```
t = 0                        spotlight turns on (LEAD_MS = 0.5 s before the legs)
t = 0.7 s − LEGS_LAG_MS      START sent over ESP-NOW to the legs board (it closes its relay at 0.7 s)
t = 0.7 s − AUDIO_LAG_MS     "play" sent on elf/audio, and the show's track started on the DFPlayer,
                             so the sound starts at t = 0.7 s
t = 0.7 s                    legs board's relay closes and holds the elf's button: legs start kicking, sound starts
every KICK_MS (5 s) after    the legs board lets go for KICK_GAP_MS (100 ms) and presses again (it runs this
                             cycle itself), restarting the toy's kick routine before it stops on its own
t = 0.7 s + SHOW_MS          STOP sent to the legs, light goes off: legs, light and sound all end together
   (or: when the DFPlayer track ends)
```

**With a DFPlayer, the track sets the show's length.** The show runs while BUSY says the track is playing, and ends (legs, light) when it stops. BUSY is debounced (20 ms) and isn't trusted for the first 100 ms after `play`. The show falls back to `SHOW_MS`, and stops the DFPlayer at the end, in these cases:

- no DFPlayer was found at boot;
- the sequence has no track;
- BUSY doesn't go LOW within 1 s of `play` (missing file, or the BUSY wire isn't connected).

A BUSY stuck LOW ends the show after 2 minutes (`MAX_TRACK_MS`).

The track for each kind of show is set in one table at the top of `elf.ino`. The sequence is the show's trigger: `motion` (PIR), `manual` (`elf/light/set ON`) or `test` (serial `t`). Track 0 means no sound.

```cpp
const SequenceTrack SEQUENCE_TRACKS[] = {
  { "motion", 1 },  // 0001.mp3, elf intro
  { "manual", 1 },  // 0001.mp3, elf intro
  { "test",   1 },  // 0001.mp3, elf intro
};
```

Volume defaults to `AUDIO_VOLUME` (30, the maximum; range 0–30; set the loudness with the hardware volume knob), also at the top of `elf.ino`. Change it at runtime with `elf/config/set` `{"volume":30}`. It takes effect immediately, even during a show. The player is set up in the background 1.5 s after boot, which is the DFPlayer's start-up time. `begin()` with ACK is tried first, then without ACK and with a reset (clone boards often don't ACK). Presence is confirmed by asking for the volume. If no player answers, the serial log says `DFPlayer NOT found` and everything else runs without it. It keeps looking every 3 s in the background, so fixing the wiring doesn't need a restart. `audio: DFPlayer found` appears when it answers. The audio code is in `audio.h` / `audio.cpp`.

`SHOW_MS` (14340) is exactly the length of `001.mp3`, which is trimmed so the sound starts and ends right at the edges of the file. Each step is timed from the show's start, not from the previous step, so small delays in `loop()` never add up.

| State | What happens | Next |
|---|---|---|
| `WARMUP` | 60 s for the PIR to settle. Light off, relay open. | Prints `ARMED`, goes to `IDLE` |
| `IDLE` | Waits for confirmed projector readiness and a low then high PIR reading (when mode is `AUTO`). | Prints `MOTION`, goes to `LEAD_IN` |
| `LEAD_IN` | Light fades up over `LEAD_MS`. Sends the sound cue `AUDIO_LAG_MS` before the end. | `SHOW` |
| `SHOW` | Light full, elf's button held (re-pressed every 5 s, legs kicking), sound playing, for `SHOW_MS`. Motion is ignored. | Light off, relay open, `stop` sent; `COOLDOWN` |
| `COOLDOWN` | Motion ignored for `COOLDOWN_MS` (5 s). | `IDLE` |

The relay is closed only in `SHOW`. Entering any other state opens it, and so does `RESTART`. It's open at boot and during the warm-up.

### Timings

| Constant | `config/set` key | Default | Meaning |
|---|---|---|---|
| `LEAD_MS` | `lead_ms` | 500 | Light comes on this long before the legs and sound start |
| `SHOW_MS` | `show_ms` | 14340 | Legs and sound duration. **Must match the sound file's length.** |
| `AUDIO_LAG_MS` | `audio_lag_ms` | 40 | How early the main board cues the DFPlayer and publishes `play` before the legs start. |
| `COOLDOWN_MS` | `cooldown_ms` | 5000 | Motion ignored after a show |
| `AUDIO_VOLUME` | `volume` | 30 | DFPlayer volume, 0–30. The only key that can change during a show. |
| `KICK_MS` | `kick_ms` | 5000 | During the show, the button is held this long before each re-press (500-60000) |
| `KICK_GAP_MS` | `kick_gap_ms` | 100 | How long the button is let go between presses (20-2000) |
| `LEGS_LAG_MS` | `legs_lag_ms` | 5 | START is sent to the legs board this much early (0–`lead_ms`) to cover the ESP-NOW delay |

`kick_ms` and `kick_gap_ms` can be changed over MQTT like the other timings (not during a show), for example `{"kick_ms":3000,"kick_gap_ms":250}`; the constants in the sketch are the defaults. The re-press cycle is timed from the moment the legs start, so it doesn't drift, and the last press is simply cut off when the show ends.

**Tuning the sync:** if the sound starts noticeably *after* the legs, raise `audio_lag_ms`; if it starts *before*, lower it. For Mac playback tests, 40 ms was measured with the MacBook's built-in speakers: about 10 ms for MQTT and 4–45 ms for the player to start. **Bluetooth speakers or headphones add roughly 150–250 ms**, so use about 250 with them.

If you replace the sound, trim the silence from both ends and set `show_ms` to the new length. `afinfo file.mp3` shows the length, and `kick-player` prints it when it loads.

### Serial log of a show

```
[60.000s] ARMED
[72.416s] MOTION
[72.416s] SHOW START (motion)
[72.416s] state -> LEAD_IN
[73.076s] audio -> play
[73.116s] state -> SHOW
[73.116s] ELF KICK (motion)
[73.117s] elf -> HELD
[78.116s] elf -> gap
[78.216s] elf -> HELD again (re-press 1)
[83.216s] elf -> gap
[83.316s] elf -> HELD again (re-press 2)
[87.456s] elf -> RELEASED
[87.456s] audio -> stop
[87.456s] SHOW END, LIGHT OFF
[87.456s] state -> COOLDOWN
[92.456s] state -> IDLE
```

### Testing without the PIR

Type a letter in the serial monitor and press Enter:

| Key | What it does |
|---|---|
| `t` | Starts a full show right away (light, legs, sound), without the PIR. Its sequence is `test` in the track table. Works during the warm-up too, and is ignored while a show is running. |
| `r` | Turns the motion sensor off, or back on. It's the same as `elf/mode/set OFF` / `AUTO` and updates `elf/mode`. A running show isn't stopped. A retained `elf/mode/set` on the broker overrides it on the next reconnect. |
| `k` | Sends one short legs press (`ELF_PULSE_MS`, 300 ms) to the legs board, which you'll hear as a relay click there. Ignored during the 60-second warm-up. |
| `l` | Requests a round trip and prints the completed probe result. |

Publishing `ON` to `elf/light/set` also runs a full show (see below).

Motion during playback, either fade, or cooldown is discarded. A PIR held high across the return to idle cannot start another show: it must read low after both cooldown and projector readiness, then high. Projector updates never change the operator’s `AUTO` / `OFF` setting. Manual shows remain available while motion is inhibited, including when MQTT or the projector is offline.

The board's on-board blue LED (GPIO2) mirrors the raw PIR output, and `PIR: HIGH` / `PIR: LOW` lines are logged for debugging.

Pins and timings are named constants at the top of `elf.ino`. All timing uses `millis()`, so `loop()` never blocks.

## Two-board setup

```
 PIR ─┐                                         ┌─ elf-legs (responder)
      ├─ elf, this board (initiator) ──ESP-NOW──┤   GPIO25 → PN2222 → relay across the
 spotlight, DFPlayer, WiFi/MQTT                 └─  elf's try-me button; own USB 5V
```

The main board owns the show: PIR, spotlight, sound and the clock. At `LEAD_MS − LEGS_LAG_MS` it sends **START** `{kick_ms, kick_gap_ms, max_ms}` to the legs board, **STOP** at the end (or on `light/set OFF`), a **HEARTBEAT** every second while kicking, and **PULSE** for the serial `k` test. START and STOP go out three times back to back with the same sequence number; the legs board drops the repeats. The legs board runs the hold / release / re-press cycle by itself from the moment START arrives, so one lost frame never skips a press. Frame layout and helpers are in `elf_link.h`, which `elf-legs/` uses through a symlink.

Failsafes: the legs board lets go of the relay on STOP, after `max_ms`, or after 3 s without a show heartbeat. If the legs board is offline, a show still runs with light and sound, and the log says `legs offline: no kick`.

**Pairing.** Each board prints its MAC at boot (`ESP-NOW: this board's MAC AA:BB:...`) and only talks to the one MAC it's told. Flash the legs board first, copy its MAC into this board's `secrets.h` as `LEGS_MAC`, then copy this board's MAC into `elf-legs/secrets.h` as `MAIN_MAC` and re-flash the legs board.

**WiFi channel.** ESP-NOW uses the radio's current channel, which is the router's. On a multi-access-point network, check that both boards actually joined the same 2.4 GHz channel. If the router changes channel, both boards follow it, but they can briefly lose each other. A router that stays on a fixed channel is the most reliable.

Schematics for both boards are in [`hardware/`](hardware/README.md) (KiCad).

## WiFi and MQTT

The board connects to WiFi and then to an MQTT broker in the background. It publishes everything it does and accepts commands. Manual shows keep working with or without a network; automatic motion requires the projector to be ready, and both connections retry on their own.

### Setup

```sh
cp secrets.example.h secrets.h   # only if secrets.h doesn't exist yet
```

In `secrets.h`, set:

- `WIFI_SSID` and `WIFI_PASSWORD`. The ESP32 only joins **2.4 GHz** networks.
- `MQTT_HOST` and `MQTT_PORT`, the broker's address. Port 1883 is plain MQTT.
- `MQTT_USER` and `MQTT_PASSWORD`. Leave both as `""` if the broker has no login.

`secrets.h` is in `.gitignore` and never gets committed. The sketch won't compile without it.

Serial output on a good connection:

```
[0.012s] WiFi connecting to my-network
[2.341s] WiFi connected to my-network, IP 192.168.1.42, signal -58 dBm
[2.342s] MQTT connecting to 192.168.1.10:1883 as elf-1A2B3C4D5E6F
[2.398s] MQTT connected
```

### MQTT events and prop actions

These are the default topics. An empty listener cell means no live prop subscribes to that event. The main board drives the spotlight and DFPlayer locally and commands the legs over ESP-NOW.

| Topic | Payload | Listening prop | What happens |
|---|---|---|---|
| `elf/audio` | `stop` | Raspberry Pi projector (`projector-santa.sh`) | At show end, including an early stop, fades from the idle loop into a random Santa video, then back to the loop. Ignores cues while a Santa video plays. |
| `elf/audio` | `play` | | Signals the start of show audio. |
| `elf/projector/state` | `busy` / `idle` / `offline` (retained) | Main board | Inhibits motion during startup, playback, both fades, or player unavailability. `idle` is published only after the loop’s fade-in completes; live confirmation is required to rearm. |
| `elf/projector/query` | Unique boot/sequence token, e.g. `1234abcd-00000001` | Pi player | Requests the live state after the stop cue, on reconnect, or while waiting. Not retained. |
| `elf/projector/ack` | `<token>:busy` / `<token>:idle` / `<token>:offline` | Main board | Only a matching, non-retained `idle` reply releases the motion gate. Not retained. |
| `elf/intro/end` | `end` | | Reports that the intro track finished naturally during a playback test. |
| `elf/light/set` | `ON` | Main board | Starts a manual show with spotlight, sound and legs, even during warm-up or with motion disabled. Ignores the command if a show is running. |
| `elf/light/set` | `OFF` | Main board | Ends a running show, turns off the spotlight, stops the legs and sound, sends `elf/audio` `stop`, and enters cooldown. |
| `elf/mode/set` | `AUTO` / `OFF` | Main board | Enables / disables motion-triggered shows. A running show finishes normally. |
| `elf/config/set` | JSON object, e.g. `{"volume":20}` | Main board | Applies valid volume changes immediately and accepts timing changes between shows. See [Timings](#timings) for all keys. |
| `elf/cmd` | `PING` | Main board | Replies on `elf/pong` with uptime, WiFi signal strength and show state. |
| `elf/cmd` | `PING_LEGS` | Main board | Requests a round trip. Watch `elf/legs/probe` for the completed result. |
| `elf/cmd` | `RESTART` | Main board | Shuts down the outputs, sends `elf/audio` `stop` if a show is running, publishes `offline`, and reboots. |
| `elf/kick` | `motion` / `manual` / `test` / `preview` / `serial test` | | Reports why the main board requested a kick. The serial `k` command produces `serial test` for a single press. |
| `elf/status` | `online` / `offline` | | Reports the main board’s MQTT availability. The broker publishes `offline` if the connection drops unexpectedly. |
| `elf/state` | `WARMUP` / `IDLE` / `LEAD_IN` / `SHOW` / `COOLDOWN` | | Reports the current phase of the show controller. |
| `elf/light` | `ON` / `OFF` | | Reports whether the show light is on. |
| `elf/motion` | `1` / `0` | | Reports the raw PIR output, high / low. |
| `elf/mode` | `AUTO` / `OFF` | | Reports whether motion can start a show. |
| `elf/config` | JSON object | | Reports the current timing settings and DFPlayer volume. |
| `elf/info` | JSON with `ip`, `rssi`, `client_id`, `uptime_s` | | Reports the main board’s network details on connection. |
| `elf/legs/status` | `online` / `offline` | | Reports whether the main board has heard from the legs in the last five seconds. |
| `elf/legs/probe` | Retained JSON | | Latest completed round-trip check, republished on MQTT reconnect. |
| `elf/legs/state` | `IDLE` / `KICKING` | | Reports the last state received from the legs. |
| `elf/legs/rssi` | Signal strength in dBm, e.g. `-52` | | Reports the strength of the legs’ ESP-NOW signal at the main board. |
| `elf/pong` | JSON with `uptime_s`, `rssi`, `state` | | Returns the main board’s snapshot to whoever sent `PING`. |

Run `make mqtt MQTT_ARGS="elf/status elf/legs/#"` from `elf/` to watch both controller availability and the legs link. The main board sends a token at startup, retries every 5 s after failure, and rechecks every 10 s after success. Serial `l` or MQTT `PING_LEGS` requests an immediate check. Concurrent requests share the outstanding probe. Each result has a probe ID and main-board uptime. A retained result describes the last check and can outlive the main board's MQTT session.

| Probe result | Interpretation |
|---|---|
| `verified` | The configured peer echoed this probe's token within 1.5 s. `elapsed_ms` is round-trip time. |
| `peer_setup_failed` / `send_rejected` | Check the ESP error name in `error` and the configured `peer_mac`. |
| `radio_delivery_failed` | The radio reported delivery failure. Check power, channel, address, and range. |
| `delivered_no_pong` | The radio delivered the probe but no matching reply arrived by the deadline. Check the return path and the legs firmware version. |
| `delivery_unknown_no_pong` | No matching reply arrived and no delivery callback could be attributed to this probe, e.g. because show traffic overlapped. |

Compare `main_channel` with the legs boot log. A successful reply also supplies `pong_channel` and `pong_rssi_dbm` (both zero when unavailable). `status_seen` reports recent one-way status and `consecutive_failures` resets on verification. Flash the legs first, then the main board, to enable round-trip checks. Older legs firmware still sends periodic status but cannot echo a probe token.

The Pi player owns its MQTT connection and publishes its actual state on reconnect. Clean exit publishes retained `offline`; process failure or connection loss uses a retained `offline` Last Will (15-second keepalive). Install its dependency on the Pi with `sudo apt install mpv python3 python3-paho-mqtt`. The launcher passes broker credentials through the environment and replaces itself with the player, so no surviving launcher can advertise readiness. `--now` uses the same busy/idle transitions as MQTT cues.

Before every show-end `stop`, including early stops, the main board invalidates readiness. It sends a fresh query every two seconds while inhibited, after the stop on the same MQTT connection. The player accepts the stop and marks itself busy synchronously before answering subsequent queries. A cached `idle` cannot clear this handoff. If the QoS 0 stop was lost, a matching live idle reply reconciles the wait without replaying the missed Santa clip. Queries also recover missed state messages and player restarts. Disconnects or an overflowing receive queue invalidate readiness and outstanding tokens. The retry interval alone never rearms motion.

The main board sends audio cues immediately at QoS 0. It retains the status topics from `elf/status` through `elf/legs/rssi` in the table and refreshes available values when it reconnects. Audio cues, kick reports, pongs and the Mac’s intro-end cue are transient.

For timing updates, the main board accepts `lead_ms` from 0–5000, `show_ms` from 1000–600000, `cooldown_ms` from 0–600000, and both lag values from 0 through `lead_ms`. The [timings table](#timings) lists the kick and volume ranges. An out-of-range value rejects the whole update.

Text commands to the main board are case-insensitive. Publish `elf/light/set` and `elf/cmd` without retain because the board ignores retained copies of those commands. Retain `elf/mode/set` or `elf/config/set` to restore settings on reconnect. The broker keeps only the latest payload per topic, so include every setting you want to restore in one config message, for example `{"volume":30,"audio_lag_ms":60}`.

### Try it

With [Mosquitto](https://mosquitto.org/) installed (`brew install mosquitto`), on any machine that can reach the broker:

```sh
# watch everything
mosquitto_sub -h 192.168.1.10 -t 'elf/#' -v

# send commands
mosquitto_pub -h 192.168.1.10 -t elf/light/set -m ON
mosquitto_pub -h 192.168.1.10 -t elf/light/set -m OFF
mosquitto_pub -h 192.168.1.10 -t elf/mode/set -m OFF -r
mosquitto_pub -h 192.168.1.10 -t elf/config/set -m '{"volume":30}' -r
mosquitto_pub -h 192.168.1.10 -t elf/cmd -m PING
```

Add `-u <user> -P <password>` if the broker has a login.

### Test audio cues on a Mac

During testing, run `kick-sound.sh` to hear the MQTT audio cues as playback of `001.mp3` on the Mac. Leave the script off during the live show to avoid doubling the DFPlayer audio.

```sh
./kick-sound.sh      # Ctrl+C (or kill) to stop
```

- It listens on `elf/audio` and passes each `play` / `stop` to `kick-player`, a small Swift program (`kick-player.swift`) that keeps the sound loaded in memory and starts it within a few milliseconds. Launching `afplay` for each sound took 300–800 ms, and varied too much to stay in sync.
- The script builds `kick-player` into `build/` on first run, and again whenever the source changes. This needs `swiftc`, from the Xcode Command Line Tools.
- When the sound plays to its end, it publishes `end` on `elf/intro/end` (QoS 1, not retained). A sound stopped early, because the show was cut short, sends nothing.
- It reads the broker settings from `secrets.h`. The MQTT login is passed to `mosquitto_sub` and `mosquitto_pub` through a private, temporary options file, not on the command line, where `ps` would show the password.
- If the broker is unreachable, it retries every 5 seconds. Environment variables override the defaults, for example `SOUND=other.mp3 ./kick-sound.sh` or `END_TOPIC=…`. It needs `brew install mosquitto`.

Measured end to end, the sound started about 13 ms after the legs, using the built-in speakers.

The ESP32 turns off WiFi power saving (`WiFi.setSleep(false)`), because modem sleep delayed the sound cue by up to half a second.

### Troubleshooting

- **WiFi never connects:** check the network name and password (both are case-sensitive) and that the network is 2.4 GHz. Signal weaker than about -80 dBm is unreliable.
- **`track didn't start (BUSY never went LOW)`** but you hear the sound: the BUSY wire isn't reaching GPIO4. With it working, the log shows `audio: BUSY -> LOW (playing)` right after `play track`.
- **`no DFPlayer: show timed by show_ms`** at the start of a show: the player hasn't been found (see the next item). The show runs on the `show_ms` timer, without sound.
- **`DFPlayer NOT found`:** check that TX and RX are crossed (DFPlayer TX → GPIO16), the 1 kΩ on RX, 5V on VCC, and that a FAT32 card is inserted.
- **`player error 6: cannot find file`** or **`5: file index out of bound`:** the track number is larger than the number of files on the card.
- **`legs OFFLINE` / `legs offline: no kick`:** the legs board isn't powered or isn't answering. Check its serial log for its MAC, that both `LEGS_MAC` and `MAIN_MAC` are right, that both boards joined the same WiFi network (the legs log shows `WiFi connected ... channel N`), and that you re-flashed after editing `secrets.h`. `l` on the serial monitor pings it.
- **`LEGS_MAC is not set`:** `secrets.h` still has the all-zero placeholder.
- **MQTT never connects:** check `MQTT_HOST` and `MQTT_PORT`, that the broker accepts connections from the network (Mosquitto 2.x only listens on localhost unless configured otherwise), and the username and password.

## Projector videos

The videos for the projector scripts (`projector/projector.sh` on a Mac, `projector/projector-santa.sh` on the Pi) live in `projector/` and are stored with [Git LFS](https://git-lfs.com), since `loop.mp4` alone is about 390 MB. Install it before cloning, or the files come down as small pointer text files:

```sh
brew install git-lfs && git lfs install
git clone git@github.com:nicobistolfi/arduino.git   # or, in an existing clone: git lfs pull
```

| File | Used for |
|---|---|
| `projector/santa-001.mp4` | Santa video played when the show ends: `projector-santa.sh` reacts to the `stop` message on `elf/audio` (`santa-*.mp4` are picked at random) |
| `projector/loop.mp4` | Idle loop for the projector |
| `projector/loop-30s.mp4` | 30 s idle loop, played on repeat by `projector-santa.sh` |
| `projector/loop-fade.mp4` | Idle loop variant with faded ends |

## Build and upload

From this folder:

```sh
arduino-cli board list                       # find your port
arduino-cli compile -u -p /dev/cu.usbserial-0001
arduino-cli monitor -p /dev/cu.usbserial-0001 -c baudrate=115200,dtr=off,rts=off
```

Keep `dtr=off,rts=off` on the monitor. With the defaults, the CP2102's auto-reset lines hold the ESP32 in reset and the monitor shows only garbage. Press the board's **EN** button to restart the sketch while watching.

The board (`esp32:esp32:esp32`) is set in `sketch.yaml`. It needs the ESP32 core; see the root README.

### Libraries

| Library | Version | Install |
|---|---|---|
| DFRobotDFPlayerMini | 1.0.6 | `arduino-cli lib install DFRobotDFPlayerMini@1.0.6` |

WiFi, ESP-NOW and the MQTT client come with the ESP32 core.

If the upload stalls at `Connecting...`, hold the board's **BOOT** button until it starts writing.

### Projector interlock verification

Local regression checks (no connected hardware required):

```sh
python3 -m unittest discover -s elf/tests -v  # from repository root
c++ -std=c++11 elf/tests/projector_gate_test.cpp -o /tmp/elf-projector-gate-test
/tmp/elf-projector-gate-test
arduino-cli compile elf
bash -n elf/projector/projector-santa.sh
```

On the installed props, verify these scenarios before deployment:

- Play a clip longer than cooldown; trip the PIR during the clip and return fade. Hold high across idle, then read low/high: exactly one automatic show should start.
- Stop a show early with `elf/light/set OFF`, delay the projector’s busy update, and check inhibition. Test manual starts and mode `OFF` during the wait.
- Start the boards/player in both orders; exit the player cleanly and kill it unexpectedly; disconnect MQTT during playback and restart the Pi. Motion must remain inhibited until live readiness is confirmed.
- Drop a stop cue or busy/idle update and check recovery through matching query/ack tokens. No missed cue is replayed, and no timeout by itself permits motion.
