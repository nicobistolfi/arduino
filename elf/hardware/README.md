# Schematics

KiCad 9/10 schematics for the two boards. Schematics only, no PCB: both boards are still built on breadboard.

| File | What |
|---|---|
| `kicad/elf.kicad_pro` | Open this in KiCad |
| `kicad/elf.kicad_sch` | Overview: the two boards and the ESP-NOW link (no shared nets) |
| `kicad/elf-main.kicad_sch` | Main board: ESP32, HC-SR501 PIR, spotlight driver (PN2222 + IRLB8721), DFPlayer Mini + speaker, 12V in |
| `kicad/elf-legs.kicad_sch` | Legs board: ESP32, PN2222, relay, flyback diode, the elf's button |
| `elf-schematics.pdf` | All three sheets, for a quick look |

The nets are explicit (short wire stubs ending in net labels or power symbols), so each connection can be checked against the wiring tables in [`../README.md`](../README.md) and [`../../elf-legs/README.md`](../../elf-legs/README.md). The legs sheet uses `+5V_LEGS` / `GND_LEGS` labels, not global power symbols, to show that it shares no power or ground with the main board.

The ESP32 DevKit, HC-SR501 and DFPlayer Mini are small custom symbols with only the pins this project uses. KiCad warns that their library isn't configured; that's expected. No footprints are assigned.

## Regenerating

The `.kicad_sch` files are generated. Change the circuit in `gen_kicad.py` and run it; don't edit the files by hand:

```sh
python3 gen_kicad.py        # optional argument: path to KiCad's symbols folder
/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli sch erc kicad/elf.kicad_sch
/Applications/KiCad/KiCad.app/Contents/MacOS/kicad-cli sch export pdf -o elf-schematics.pdf kicad/elf.kicad_sch
```

ERC reports no errors; the only warnings are the four custom-symbol library notes above.
