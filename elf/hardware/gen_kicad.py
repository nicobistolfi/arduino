#!/usr/bin/env python3
"""Generates the elf's KiCad schematics (KiCad 9/10 .kicad_sch text files) into ./kicad/.

    python3 gen_kicad.py [path/to/kicad/SharedSupport/symbols]

Output:  kicad/elf.kicad_pro, elf.kicad_sch (overview), elf-main.kicad_sch, elf-legs.kicad_sch

Stock symbols (Device:R, Device:Q_NPN, ...) are copied out of KiCad's own symbol libraries and embedded in
each sheet, so the files open without any library setup. The ESP32 DevKit, HC-SR501 and DFPlayer Mini are
small custom symbols defined below (only the pins this project uses). Every connection is a short wire stub
ending in a net label or a power symbol, so the netlist is explicit and easy to diff against README.md.
Run it again after changing a circuit here; don't hand-edit the generated files.
"""
import json
import os
import sys
import uuid

SYMBOLS = sys.argv[1] if len(sys.argv) > 1 else \
    "/Applications/KiCad/KiCad.app/Contents/SharedSupport/symbols"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "kicad")
PROJECT = "elf"
NS = uuid.UUID("6c1e5d2a-3f4b-4d57-9a41-1f0c9e2b7a10")


def uid(*parts):
    """Stable UUIDs, so regenerating produces the same files (clean git diffs)."""
    return str(uuid.uuid5(NS, "/".join(parts)))


# ------------------------------------------------------------------ s-expression helpers

def parse(text):
    tokens, i, n = [], 0, len(text)
    while i < n:
        c = text[i]
        if c in " \t\r\n":
            i += 1
        elif c in "()":
            tokens.append(c)
            i += 1
        elif c == '"':
            j = i + 1
            while text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            tokens.append(("s", text[i + 1:j]))
            i = j + 1
        else:
            j = i
            while j < n and text[j] not in " \t\r\n()":
                j += 1
            tokens.append(text[i:j])
            i = j
    stack, cur = [], []
    for t in tokens:
        if t == "(":
            stack.append(cur)
            cur = []
        elif t == ")":
            done, cur = cur, stack.pop()
            cur.append(done)
        else:
            cur.append(t)
    return cur[0]


def atom(x):
    return x[1] if isinstance(x, tuple) else x


def find_all(node, head):
    out = []
    for ch in node:
        if isinstance(ch, list):
            if ch and atom(ch[0]) == head:
                out.append(ch)
            out.extend(find_all(ch, head))
    return out


def extract_symbol(lib, name):
    """Raw text of one symbol from a stock .kicad_sym, renamed to lib:name for embedding."""
    text = open(os.path.join(SYMBOLS, lib + ".kicad_sym")).read()
    marker = '\n\t(symbol "%s"\n' % name
    i = text.index(marker) + 1
    depth, j = 0, i
    while True:
        if text[j] == '"':
            j += 1
            while text[j] != '"':
                j += 2 if text[j] == "\\" else 1
        elif text[j] == "(":
            depth += 1
        elif text[j] == ")":
            depth -= 1
            if depth == 0:
                break
        j += 1
    raw = text[i:j + 1]
    assert "(extends" not in raw, name + " extends another symbol; pick its parent instead"
    return raw.replace('(symbol "%s"' % name, '(symbol "%s:%s"' % (lib, name), 1)


def stock_pins(raw):
    """[(number, name, x, y, angle)] of a symbol in lib coordinates (y up)."""
    pins = []
    for p in find_all(parse(raw), "pin"):
        at = [c for c in p if isinstance(c, list) and atom(c[0]) == "at"][0]
        name = [c for c in p if isinstance(c, list) and atom(c[0]) == "name"][0]
        num = [c for c in p if isinstance(c, list) and atom(c[0]) == "number"][0]
        pins.append((atom(num[1]), atom(name[1]), float(at[1]), float(at[2]), int(float(at[3]))))
    return pins


# ------------------------------------------------------------------ custom symbols

FONT = "(effects (font (size 1.27 1.27)))"


def custom_symbol(name, ref_prefix, width, pin_list):
    """A rectangle with pins. pin_list = [(side, number, name, electrical_type)], side in L R T B.
    Returns (lib text, pins in the same shape stock_pins() gives)."""
    rows = max(sum(1 for p in pin_list if p[0] == "L"), sum(1 for p in pin_list if p[0] == "R"), 1)
    half_h = max((rows * 2.54) / 2 + 1.27, 8.89)
    half_w = width / 2
    pins, out = [], []
    counts = {"L": 0, "R": 0, "T": 0, "B": 0}
    for side, num, pname, etype in pin_list:
        k = counts[side]
        counts[side] += 1
        if side == "L":
            x, y, a = -half_w - 2.54, half_h - 2.54 - k * 2.54, 0
        elif side == "R":
            x, y, a = half_w + 2.54, half_h - 2.54 - k * 2.54, 180
        elif side == "T":
            x, y, a = 0, half_h + 2.54, 270
        else:
            x, y, a = 0, -half_h - 2.54, 90
        pins.append((num, pname, x, y, a))
        out.append('\t\t\t(pin %s line (at %.2f %.2f %d) (length 2.54) (name "%s" %s) (number "%s" %s))'
                   % (etype, x, y, a, pname, FONT, num, FONT))
    text = f'''\t\t(symbol "{name}"
\t\t\t(pin_names (offset 1.016))
\t\t\t(exclude_from_sim no) (in_bom yes) (on_board yes)
\t\t\t(property "Reference" "{ref_prefix}" (at 0 {half_h + 5.08:.2f} 0) {FONT})
\t\t\t(property "Value" "{name}" (at 0 {-half_h - 5.08:.2f} 0) {FONT})
\t\t\t(property "Footprint" "" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))
\t\t\t(property "Datasheet" "" (at 0 0 0) (effects (font (size 1.27 1.27)) (hide yes)))
\t\t\t(symbol "{name}_0_1"
\t\t\t\t(rectangle (start {-half_w:.2f} {half_h:.2f}) (end {half_w:.2f} {-half_h:.2f})
\t\t\t\t\t(stroke (width 0.254) (type default)) (fill (type background)))
\t\t\t)
\t\t\t(symbol "{name}_1_1"
''' + "\n".join(out) + '''
\t\t\t)
\t\t)'''
    return text, pins


# ------------------------------------------------------------------ sheet builder

class Sheet:
    def __init__(self, filename, title, root_uuid, sheet_uuid, paper="A3"):
        self.filename, self.title, self.paper = filename, title, paper
        self.path = "/%s/%s" % (root_uuid, sheet_uuid)
        self.lib = {}        # lib_id -> (symbol text, pins)
        self.body = []       # instances, wires, labels, notes
        self.refs = {}       # prefix -> count
        self.counter = 0
        # Nets drawn as power symbols. Those are global across sheets, so the legs board (its own supply, its own
        # GND) uses plain labels instead and stays electrically separate from the main board.
        self.power_nets = ("GND", "+5V", "+12V")

    def _id(self, what):
        self.counter += 1
        return uid(self.filename, what, str(self.counter))

    def use_stock(self, lib, name):
        lib_id = "%s:%s" % (lib, name)
        if lib_id not in self.lib:
            raw = extract_symbol(lib, name)
            self.lib[lib_id] = ("\t\t" + raw.replace("\n", "\n\t"), stock_pins(raw))
        return lib_id

    def use_custom(self, name, ref_prefix, width, pin_list):
        if name not in self.lib:
            text, pins = custom_symbol(name, ref_prefix, width, pin_list)
            self.lib[name] = (text.replace('(symbol "%s"' % name, '(symbol "%s"' % name, 1), pins)
        return name

    def next_ref(self, prefix):
        self.refs[prefix] = self.refs.get(prefix, 0) + 1
        return "%s%d" % (prefix, self.refs[prefix]) if prefix != "#PWR" and prefix != "#FLG" else "%s%02d" % (prefix, self.refs[prefix])

    def place(self, lib_id, x, y, ref_prefix, value, nets, no_connect=(), power=False, value_at=None):
        """Places a symbol at (x, y) and ends every pin in `nets` ({pin number: net name}) with a stub + label/power symbol.
        Pins in no_connect get a no-connect flag."""
        pins = self.lib[lib_id][1]
        ref = self.next_ref(ref_prefix)
        iid = self._id("sym-" + ref)
        props = [
            ("Reference", ref, x + 3.81, y - 2.54, "left", False),
            ("Value", value, x + 3.81, y, "left", False),
            ("Footprint", "", x, y, "left", True),
            ("Datasheet", "", x, y, "left", True),
        ]
        lines = [f'\t(symbol (lib_id "{lib_id}") (at {x:.2f} {y:.2f} 0) (unit 1)',
                 '\t\t(exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no)',
                 f'\t\t(uuid "{iid}")']
        for pname, pval, px, py, just, hide in props:
            hidden = " (hide yes)" if (hide or (power and pname == "Reference")) else ""
            if value_at is not None and pname == "Value":
                px, py = value_at
            lines.append(f'\t\t(property "{pname}" "{pval}" (at {px:.2f} {py:.2f} 0) '
                         f'(effects (font (size 1.27 1.27)) (justify {just}){hidden}))')
        for num, _n, _x, _y, _a in pins:
            lines.append(f'\t\t(pin "{num}" (uuid "{uid(iid, "pin", num)}"))')
        lines.append(f'\t\t(instances (project "{PROJECT}" (path "{self.path}" (reference "{ref}") (unit 1))))')
        lines.append("\t)")
        self.body.append("\n".join(lines))

        import math
        for num, pname, px, py, ang in pins:
            sx, sy = x + px, y - py  # pin connection point in schematic coordinates (y down)
            if num in no_connect:
                self.body.append(f'\t(no_connect (at {sx:.2f} {sy:.2f}) (uuid "{self._id("nc")}"))')
                continue
            if num not in nets:
                raise SystemExit(f"{ref} ({value}) pin {num} {pname!r} has no net")
            net = nets[num]
            dx, dy = -math.cos(math.radians(ang)), math.sin(math.radians(ang))  # outward, schematic coordinates
            dx, dy = round(dx), round(dy)
            ex, ey = sx + dx * 5.08, sy + dy * 5.08
            self.wire(sx, sy, ex, ey)
            self.net_end(net, ex, ey, dx, dy)
        return ref

    def wire(self, x1, y1, x2, y2):
        self.body.append(f'\t(wire (pts (xy {x1:.2f} {y1:.2f}) (xy {x2:.2f} {y2:.2f})) '
                         f'(stroke (width 0) (type default)) (uuid "{self._id("wire")}"))')

    def net_end(self, net, x, y, dx, dy):
        if net in self.power_nets:
            lib_id = self.use_stock("power", net)
            ref = self.next_ref("#PWR")
            iid = self._id("pwr-" + ref)
            self.body.append(
                f'\t(symbol (lib_id "{lib_id}") (at {x:.2f} {y:.2f} 0) (unit 1)\n'
                f'\t\t(exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (uuid "{iid}")\n'
                f'\t\t(property "Reference" "{ref}" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) (hide yes)))\n'
                f'\t\t(property "Value" "{net}" (at {x:.2f} {y + (3.81 if net == "GND" else -3.81):.2f} 0) {FONT})\n'
                f'\t\t(property "Footprint" "" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) (hide yes)))\n'
                f'\t\t(property "Datasheet" "" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) (hide yes)))\n'
                f'\t\t(pin "1" (uuid "{uid(iid, "pin")}"))\n'
                f'\t\t(instances (project "{PROJECT}" (path "{self.path}" (reference "{ref}") (unit 1))))\n\t)')
        else:
            angle = {(1, 0): 0, (-1, 0): 180, (0, -1): 90, (0, 1): 270}[(dx, dy)]
            just = {0: "left bottom", 180: "right bottom", 90: "left bottom", 270: "right bottom"}[angle]
            self.body.append(f'\t(label "{net}" (at {x:.2f} {y:.2f} {angle}) '
                             f'(effects (font (size 1.27 1.27)) (justify {just})) (uuid "{self._id("label")}"))')

    def flag(self, net, x, y):
        """PWR_FLAG on a power net: tells ERC the net is driven (USB / the 12V supply)."""
        lib_id = self.use_stock("power", "PWR_FLAG")
        ref = self.next_ref("#FLG")
        iid = self._id("flg-" + ref)
        self.body.append(
            f'\t(symbol (lib_id "{lib_id}") (at {x:.2f} {y:.2f} 0) (unit 1)\n'
            f'\t\t(exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (uuid "{iid}")\n'
            f'\t\t(property "Reference" "{ref}" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) (hide yes)))\n'
            f'\t\t(property "Value" "PWR_FLAG" (at {x:.2f} {y - 3.81:.2f} 0) (effects (font (size 1.27 1.27)) (hide yes)))\n'
            f'\t\t(property "Footprint" "" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) (hide yes)))\n'
            f'\t\t(property "Datasheet" "" (at {x:.2f} {y:.2f} 0) (effects (font (size 1.27 1.27)) (hide yes)))\n'
            f'\t\t(pin "1" (uuid "{uid(iid, "pin")}"))\n'
            f'\t\t(instances (project "{PROJECT}" (path "{self.path}" (reference "{ref}") (unit 1))))\n\t)')
        self.wire(x, y, x, y + 5.08)
        self.net_end(net, x, y + 5.08, 0, 1)

    def note(self, text, x, y, size=1.27):
        text = text.replace('"', "'").replace("\n", "\\n")
        self.body.append(f'\t(text "{text}" (exclude_from_sim yes) (at {x:.2f} {y:.2f} 0) '
                         f'(effects (font (size {size} {size})) (justify left top)) (uuid "{self._id("note")}"))')

    def render(self, root_uuid=None, is_root=False):
        head = f'''(kicad_sch
\t(version 20250114)
\t(generator "gen_kicad.py")
\t(generator_version "1.0")
\t(uuid "{self.path.split("/")[1] if is_root else self.path.split("/")[2]}")
\t(paper "{self.paper}")
\t(title_block (title "{self.title}") (company "elf") (comment 1 "Generated by hardware/gen_kicad.py; edit the script, not this file"))
\t(lib_symbols
'''
        libs = "\n".join(text for text, _ in self.lib.values())
        return head + libs + "\n\t)\n" + "\n".join(self.body) + "\n\t(sheet_instances (path \"/\" (page \"1\")))\n\t(embedded_fonts no)\n)\n"


# ------------------------------------------------------------------ the circuits

ROOT_UUID = uid("root")
MAIN_UUID = uid("sheet-main")
LEGS_UUID = uid("sheet-legs")


def main_sheet():
    s = Sheet("elf-main.kicad_sch", "elf main board (initiator): PIR, spotlight, DFPlayer, WiFi/MQTT", ROOT_UUID, MAIN_UUID)
    esp = s.use_custom("ESP32_DevKit_30pin_main", "U", 40.64, [
        ("L", "27", "GPIO27", "bidirectional"),
        ("L", "26", "GPIO26", "bidirectional"),
        ("R", "17", "GPIO17 (TX2)", "bidirectional"),
        ("R", "16", "GPIO16 (RX2)", "bidirectional"),
        ("R", "4", "GPIO4", "bidirectional"),
        ("T", "VIN", "VIN (5V)", "power_in"),
        ("B", "GND", "GND", "power_in"),
    ])
    pir = s.use_custom("HC-SR501_PIR", "U", 20.32, [
        ("R", "2", "OUT", "output"),
        ("T", "1", "VCC", "power_in"),
        ("B", "3", "GND", "power_in"),
    ])
    dfp = s.use_custom("DFPlayer_Mini", "U", 25.4, [
        ("L", "RX", "RX", "input"),
        ("L", "TX", "TX", "output"),
        ("L", "BUSY", "BUSY", "output"),
        ("R", "SPK1", "SPK_1", "output"),
        ("R", "SPK2", "SPK_2", "output"),
        ("T", "VCC", "VCC", "power_in"),
        ("B", "GND", "GND", "power_in"),
    ])
    r = s.use_stock("Device", "R")
    q = s.use_stock("Device", "Q_NPN")
    m = s.use_stock("Device", "Q_NMOS")
    spk = s.use_stock("Device", "Speaker")
    con = s.use_stock("Connector_Generic", "Conn_01x02")

    # --- ESP32 and PIR
    s.place(esp, 190.5, 76.2, "U", "ESP32 DevKit (30-pin)", {
        "27": "PIR_OUT", "26": "LIGHT_CTRL", "17": "DF_TX2", "16": "DF_TX", "4": "DF_BUSY",
        "VIN": "+5V", "GND": "GND"})
    s.place(pir, 101.6, 76.2, "U", "HC-SR501 PIR", {"2": "PIR_OUT", "1": "+5V", "3": "GND"})
    s.note("HC-SR501: jumper on H (repeat trigger),\ntime-delay knob fully counter-clockwise.\nOUT is 3.3V, safe for the ESP32.", 83.82, 106.68)

    # --- Spotlight driver: GPIO26 -> 1k -> PN2222 -> IRLB8721 gate (1k pull-up to 5V); pin LOW = lamp on
    s.place(r, 101.6, 142.24, "R", "1k", {"1": "LIGHT_CTRL", "2": "LIGHT_BASE"}, value_at=(104.14, 142.24))
    s.place(q, 139.7, 160.02, "Q", "PN2222", {"B": "LIGHT_BASE", "C": "GATE", "E": "GND"})
    s.place(r, 101.6, 177.8, "R", "10k", {"1": "LIGHT_BASE", "2": "GND"}, value_at=(104.14, 177.8))
    s.place(r, 175.26, 142.24, "R", "1k", {"1": "+5V", "2": "GATE"}, value_at=(177.8, 142.24))
    s.place(m, 213.36, 160.02, "Q", "IRLB8721", {"G": "GATE", "D": "LAMP_NEG", "S": "GND"})
    s.place(con, 266.7, 142.24, "J", "12V spotlight", {"1": "+12V", "2": "LAMP_NEG"}, value_at=(266.7, 152.4))
    s.place(con, 266.7, 177.8, "J", "12V supply in", {"1": "+12V", "2": "GND"}, value_at=(266.7, 187.96))
    s.note("Spotlight (low side switch). The PN2222 inverts, so GPIO26 LOW = gate pulled to 5V = lamp ON,\n"
           "and GPIO26 HIGH = lamp OFF (LIGHT_INVERTED in elf.ino). Spotlight and 12V supply (-) share GND with the ESP32.",
           83.82, 119.38)

    # --- DFPlayer Mini + speaker
    s.place(r, 266.7, 76.2, "R", "1k", {"1": "DF_TX2", "2": "DF_RX"}, value_at=(269.24, 76.2))
    s.place(dfp, 330.2, 76.2, "U", "DFPlayer Mini (MP3-TF-16P)", {
        "RX": "DF_RX", "TX": "DF_TX", "BUSY": "DF_BUSY", "SPK1": "SPK_1", "SPK2": "SPK_2", "VCC": "+5V", "GND": "GND"})
    s.place(spk, 393.7, 76.2, "LS", "Speaker 3W max", {"1": "SPK_1", "2": "SPK_2"}, value_at=(393.7, 88.9))
    s.note("DFPlayer: microSD card FAT32.\nBUSY is LOW while playing (GPIO4 internal pull-up on).", 320.04, 104.14)

    # --- supplies
    s.flag("+5V", 152.4, 50.8)
    s.flag("GND", 152.4, 25.4)
    s.flag("+12V", 292.1, 142.24)
    s.note("Power: ESP32 and DFPlayer run from USB 5V (VIN). The elf's legs are NOT on this board: see elf-legs.\n"
           "GPIO25 is free (the try-me relay moved to the legs board).", 25.4, 20.32)
    return s


def legs_sheet():
    s = Sheet("elf-legs.kicad_sch", "elf legs board (responder): relay across the elf's try-me button", ROOT_UUID, LEGS_UUID)
    s.power_nets = ()  # +5V_LEGS / GND_LEGS are local labels: this board shares no net with the main board
    esp = s.use_custom("ESP32_DevKit_30pin_legs", "U", 30.48, [
        ("L", "25", "GPIO25", "bidirectional"),
        ("T", "VIN", "VIN (5V)", "power_in"),
        ("B", "GND", "GND", "power_in"),
    ])
    r = s.use_stock("Device", "R")
    q = s.use_stock("Device", "Q_NPN")
    k = s.use_stock("Relay", "SANYOU_SRD_Form_C")
    d = s.use_stock("Device", "D")
    c = s.use_stock("Device", "C_Polarized")
    con = s.use_stock("Connector_Generic", "Conn_01x02")

    s.place(esp, 76.2, 88.9, "U", "ESP32 DevKit (30-pin)", {"25": "RELAY_CTRL", "VIN": "+5V_LEGS", "GND": "GND_LEGS"})
    s.place(r, 127.0, 88.9, "R", "1k", {"1": "RELAY_CTRL", "2": "RELAY_BASE"}, value_at=(129.54, 88.9))
    s.place(q, 165.1, 106.68, "Q", "PN2222", {"B": "RELAY_BASE", "C": "COIL_LO", "E": "GND_LEGS"})
    s.place(r, 127.0, 124.46, "R", "10k", {"1": "RELAY_BASE", "2": "GND_LEGS"}, value_at=(129.54, 124.46))
    s.place(k, 215.9, 88.9, "K", "5V relay (SRD-05VDC-SL-C or module)", {
        "1": "+5V_LEGS", "2": "COIL_LO", "3": "BTN_COM", "5": "BTN_NO"}, no_connect=("4",), value_at=(215.9, 106.68))
    s.place(d, 254.0, 88.9, "D", "1N4007 flyback", {"1": "+5V_LEGS", "2": "COIL_LO"}, value_at=(256.54, 88.9))
    s.place(c, 292.1, 88.9, "C", "100uF 16V (optional)", {"1": "+5V_LEGS", "2": "GND_LEGS"}, value_at=(294.64, 88.9))
    s.place(con, 266.7, 142.24, "J", "Elf try-me button (solder to its pads)", {"1": "BTN_COM", "2": "BTN_NO"}, value_at=(266.7, 152.4))
    s.flag("+5V_LEGS", 76.2, 50.8)
    s.flag("GND_LEGS", 76.2, 25.4)
    s.note("Relay contacts (COM / NO) go across the elf's try-me button, in parallel with it:\n"
           "closing the relay = pressing the button. Contacts are isolated from the coil and from this board's GND.\n"
           "Diode stripe (cathode) to +5V. NC is unused.", 190.5, 40.64)
    s.note("Powered by its own USB 5V supply; no wire to the main board.\n"
           "Commands arrive over ESP-NOW (WiFi radio): START / STOP / PULSE / HEARTBEAT.\n"
           "10k keeps the relay open while the ESP32 boots. Check pin numbers against your relay\n"
           "(SRD-05VDC-SL-C: 1,2 coil; 3 COM; 4 NC; 5 NO).", 25.4, 142.24)
    return s


def root_sheet():
    s = Sheet("elf.kicad_sch", "elf: two ESP32 boards linked by ESP-NOW", ROOT_UUID, "", paper="A4")
    s.path = "/" + ROOT_UUID

    def block(ident, name, filename, x, y, page):
        return (f'\t(sheet (at {x} {y}) (size 76.2 25.4)\n'
                f'\t\t(exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no)\n'
                f'\t\t(stroke (width 0.1524) (type solid)) (fill (color 0 0 0 0.0))\n'
                f'\t\t(uuid "{ident}")\n'
                f'\t\t(property "Sheetname" "{name}" (at {x} {y - 1.27} 0) (effects (font (size 1.27 1.27)) (justify left bottom)))\n'
                f'\t\t(property "Sheetfile" "{filename}" (at {x} {y + 26.67} 0) (effects (font (size 1.27 1.27)) (justify left top)))\n'
                f'\t\t(instances (project "{PROJECT}" (path "/{ROOT_UUID}" (page "{page}"))))\n\t)')

    s.body.append(block(MAIN_UUID, "Main board (initiator)", "elf-main.kicad_sch", 25.4, 50.8, 2))
    s.body.append(block(LEGS_UUID, "Legs board (responder)", "elf-legs.kicad_sch", 160.02, 50.8, 3))
    s.body.append(f'\t(polyline (pts (xy 101.6 63.5) (xy 160.02 63.5)) (stroke (width 0.3) (type dash)) (uuid "{uid("link")}"))')
    s.note("ESP-NOW\n(2.4 GHz radio,\nno wires)", 116.84, 56.0)
    s.note("Main -> legs: START {kick_ms, kick_gap_ms, max_ms}, STOP, PULSE, HEARTBEAT, PING\n"
           "Legs -> main: STATUS once a second\n\n"
           "No shared nets: each board has its own USB 5V supply and its own GND.\n"
           "Both boards join the same WiFi network so their radios sit on the same channel.\n\n"
           "Main board (elf/):      PIR, 12V spotlight driver, DFPlayer Mini + speaker, WiFi/MQTT\n"
           "Legs board (elf-legs/): GPIO25 -> PN2222 -> 5V relay across the elf's try-me button", 25.4, 95.0)
    return s


def write(name, text):
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, name), "w") as f:
        f.write(text)
    print("wrote", os.path.join("kicad", name))


if __name__ == "__main__":
    write("elf-main.kicad_sch", main_sheet().render())
    write("elf-legs.kicad_sch", legs_sheet().render())
    write("elf.kicad_sch", root_sheet().render(is_root=True))
    write("elf.kicad_pro", json.dumps({
        "meta": {"filename": "elf.kicad_pro", "version": 3},
        "sheets": [[ROOT_UUID, "Root"], [MAIN_UUID, "Main board"], [LEGS_UUID, "Legs board"]],
        "text_variables": {},
    }, indent=2) + "\n")
