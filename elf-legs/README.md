# elf-legs

The **responder** half of the elf. A second ESP32 whose only job is to close a relay across the elf toy's *try me* button, so the legs kick while the main board ([`../elf`](../elf/README.md)) plays the show. It takes its orders over ESP-NOW and has no PIR, light, sound or MQTT of its own.

Runs on an **ESP32 Dev Module** (30-pin, CP2102 USB), powered by its own USB 5V supply. It shares no wire with the main board.

## Hardware

- ESP32 Dev Module (30-pin, CP2102 USB) and a USB 5V supply near the elf
- PN2222 transistor, 5V relay (a bare SRD-05VDC-SL-C or a relay module)
- 1 kΩ and 10 kΩ resistors, 1N4007 diode (not needed on a relay module that has one), optional 100 µF capacitor
- The elf animatronic, with two wires soldered to its *try me* button pads

## Wiring

| From | To |
|---|---|
| ESP32 `GPIO25` | 1 kΩ → PN2222 base |
| PN2222 base | 10 kΩ → GND (keeps the relay open while the ESP32 boots) |
| PN2222 emitter | GND |
| PN2222 collector | relay coil (−) |
| Relay coil (+) | ESP32 `VIN` (5V) |
| 1N4007 | across the coil, stripe (cathode) to 5V |
| 100 µF (optional) | 5V to GND, near the relay |
| Relay COM and NO | across the elf's *try me* button, in parallel with it |

The relay contacts are isolated from the coil, so the toy's button circuit shares nothing with this board. Never use `GPIO6–11` on the ESP32. On an SRD-05VDC-SL-C, pins 1 and 2 are the coil, 3 is COM, 4 is NC and 5 is NO; check yours. The schematic is in [`../elf/hardware`](../elf/hardware/README.md).

## Behavior

| Frame from the main board | What this board does |
|---|---|
| `START {kick_ms, kick_gap_ms, max_ms}` | Starts kicking: relay held `kick_ms`, released `kick_gap_ms`, repeat. The cycle is timed from the frame's arrival and runs here, so a lost frame never drops a press. |
| `STOP` | Releases the relay. |
| `PULSE {ms}` | One short press (the main board's serial `k` test). Ignored while kicking. |
| `HEARTBEAT` / `PING` | Show watchdog keep-alive / echo the probe token in a PONG. |

It sends `STATUS` (`IDLE` or `KICKING`, uptime) once a second and after every change. The relay always opens on `STOP`, after `max_ms`, or after 3 s without a show heartbeat. The on-board blue LED mirrors the relay. Every step is logged at 115200 baud with a timestamp:

```
[12.345s] START kick_ms=5000 kick_gap_ms=100 max_ms=122000
[12.345s] state -> KICKING
[12.345s] elf -> HELD
[17.345s] elf -> gap
[17.445s] elf -> HELD again (re-press 1)
[26.710s] STOP
[26.710s] elf -> RELEASED
```

## Setup

```sh
cp secrets.example.h secrets.h
```

Set `WIFI_SSID` / `WIFI_PASSWORD` to the **same network as the main board** (2.4 GHz). The legs board only joins it to land on the router's channel, which ESP-NOW needs. `elf_link.h` is a symlink to `../elf/elf_link.h`, the protocol shared with the main board.

Pairing, in this order:

1. Flash this board and open the monitor. It prints `ESP-NOW: this board's MAC AA:BB:CC:DD:EE:FF`.
2. Put that MAC in `../elf/secrets.h` as `LEGS_MAC` and flash the main board.
3. The main board prints its own MAC at boot. Put it in this board's `secrets.h` as `MAIN_MAC` and re-flash this board.
4. On the main board's serial monitor, type `l`: look for a probe result of `verified`. Type `k` to hear the relay click.

## Build and upload

```sh
arduino-cli compile -u -p /dev/cu.usbserial-0001
arduino-cli monitor -p /dev/cu.usbserial-0001 -c baudrate=115200,dtr=off,rts=off
```

No extra libraries: WiFi and ESP-NOW come with the ESP32 core. Keep `dtr=off,rts=off` on the monitor (see the main README). If the upload stalls at `Connecting...`, hold the board's **BOOT** button.

## Troubleshooting

- **Nothing happens on `k` or a show:** frames from any MAC other than `MAIN_MAC` are ignored, and the main board only sends to `LEGS_MAC`. Check both. An `ESP_ERR_INVALID_ARG` setup error can indicate an all-zero peer MAC.
- **`WiFi disconnected`:** ESP-NOW only works on the main board's channel; check the SSID and password.
- **Relay clicks but the legs don't move:** check the COM and NO wires on the button pads.
