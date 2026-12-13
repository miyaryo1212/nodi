#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-P-2.0
"""Write hardware/usb-status-lamp.kicad_sch.

The schematic is small enough to describe as data: where each symbol sits
and which net each pin is on. Pins get a short wire stub and a net label
(or a power symbol), so there is no hand-drawn wiring to get wrong.

Written in the KiCad 8 format; `kicad-cli sch upgrade` (hardware/Makefile)
brings it to the installed version. From then on the schematic is an
ordinary KiCad file and can be edited in KiCad.
"""

import os
import re
import sys
import uuid

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gen_symbols  # noqa: E402

OUT = os.path.join(HERE, "..", "usb-status-lamp.kicad_sch")
PROJECT = "usb-status-lamp"
LIB = "usb-status-lamp"
NAMESPACE = uuid.UUID("6f3d2f0e-7d1a-4c1e-9a53-75e2a0c0de01")
G = 1.27  # schematic grid


def uid(*parts):
    """Stable UUIDs, so that regenerating the file gives the same file."""
    return str(uuid.uuid5(NAMESPACE, "/".join(str(p) for p in parts)))


ROOT_UUID = uid("root")


def fmt(value):
    text = "%.4f" % value
    return text.rstrip("0").rstrip(".") if "." in text else text


def quote(text):
    return '"%s"' % text.replace("\\", "\\\\").replace('"', '\\"')


# ---- symbol library ---------------------------------------------------------

def library_symbols():
    """name -> (s-expression text, {pin number: (x, y)}) from gen_symbols."""
    text = gen_symbols.build()
    symbols = {}
    depth = 0
    start = None
    for index, char in enumerate(text):
        if char == "(":
            depth += 1
            if depth == 2:
                start = index
        elif char == ")":
            if depth == 2:
                block = text[start:index + 1]
                match = re.match(r'\(symbol "([^"]+)"', block)
                if match:
                    pins = {
                        number: (float(x), float(y))
                        for x, y, number in re.findall(
                            r'\(pin \w+ \w+ \(at (\S+) (\S+) \d+\).*?'
                            r'\(number "([^"]+)"', block)
                    }
                    symbols[match.group(1)] = (block, pins)
            depth -= 1
    return symbols


LIBRARY = library_symbols()


# ---- schematic builder ------------------------------------------------------

class Schematic:
    def __init__(self):
        self.items = []
        self.used = []
        self.power_count = 0
        self.flag_count = 0

    # symbol at (x, y), unrotated; returns {pin number: (x, y)}
    def place(self, name, ref, value, x, y, fields=None, ref_at=None,
              value_at=None, footprint=None, in_bom=True):
        block, pins = LIBRARY[name]
        if name not in self.used:
            self.used.append(name)
        lib_footprint = re.search(r'\(property "Footprint" "([^"]*)"', block)
        lib_datasheet = re.search(r'\(property "Datasheet" "([^"]*)"', block)
        lib_descr = re.search(r'\(property "Description" "([^"]*)"', block)
        lib_ref_at = re.search(r'\(property "Reference" "[^"]*" \(at (\S+) (\S+)', block)
        lib_value_at = re.search(r'\(property "Value" "[^"]*" \(at (\S+) (\S+)', block)
        power = "(power)" in block
        if ref_at is None:
            ref_at = (float(lib_ref_at.group(1)), float(lib_ref_at.group(2)))
        if value_at is None:
            value_at = (float(lib_value_at.group(1)), float(lib_value_at.group(2)))
        if footprint is None:
            footprint = lib_footprint.group(1)

        def prop(key, text, at=(0, 0), hidden=True, justify="left"):
            effects = "(effects (font (size 1.27 1.27))"
            if justify:
                effects += " (justify %s)" % justify
            if hidden:
                effects += " hide"
            effects += ")"
            # symbol library y points up, schematic y points down
            return "    (property %s %s (at %s %s 0) %s)" % (
                quote(key), quote(text), fmt(x + at[0]), fmt(y - at[1]),
                effects)

        out = [
            "  (symbol (lib_id %s) (at %s %s 0) (unit 1)"
            % (quote("%s:%s" % (LIB, name)), fmt(x), fmt(y)),
            "    (exclude_from_sim no) (in_bom %s) (on_board %s) (dnp no)"
            % (("no", "no") if power
               else ("yes" if in_bom else "no", "yes")),
            "    (uuid %s)" % quote(uid("symbol", ref)),
            prop("Reference", ref, ref_at, hidden=power,
                 justify=None if power else "left"),
            prop("Value", value, value_at, hidden=False,
                 justify=None if power else "left"),
            prop("Footprint", footprint),
            prop("Datasheet", lib_datasheet.group(1)),
            prop("Description", lib_descr.group(1)),
        ]
        for key, text in (fields or {}).items():
            out.append(prop(key, text))
        for number in sorted(pins, key=lambda n: int(n)):
            out.append("    (pin %s (uuid %s))"
                       % (quote(number), quote(uid("pin", ref, number))))
        out.append(
            "    (instances (project %s (path %s (reference %s) (unit 1))))"
            % (quote(PROJECT), quote("/" + ROOT_UUID), quote(ref)))
        out.append("  )")
        self.items.append("\n".join(out))
        return {number: (x + px, y - py) for number, (px, py) in pins.items()}

    def wire(self, a, b):
        self.items.append(
            "  (wire (pts (xy %s %s) (xy %s %s)) (stroke (width 0) "
            "(type default)) (uuid %s))"
            % (fmt(a[0]), fmt(a[1]), fmt(b[0]), fmt(b[1]),
               quote(uid("wire", a, b))))

    def junction(self, at):
        self.items.append(
            "  (junction (at %s %s) (diameter 0) (color 0 0 0 0) (uuid %s))"
            % (fmt(at[0]), fmt(at[1]), quote(uid("junction", at))))

    def label(self, name, at, side):
        """Net label at `at`, text running away from the pin on `side`."""
        angle, justify = {
            "right": (0, "left bottom"),
            "left": (180, "right bottom"),
            "up": (90, "left bottom"),
            "down": (270, "right bottom"),
        }[side]
        self.items.append(
            "  (label %s (at %s %s %d) (effects (font (size 1.27 1.27)) "
            "(justify %s)) (uuid %s))"
            % (quote(name), fmt(at[0]), fmt(at[1]), angle, justify,
               quote(uid("label", name, at))))

    def no_connect(self, at):
        self.items.append(
            "  (no_connect (at %s %s) (uuid %s))"
            % (fmt(at[0]), fmt(at[1]), quote(uid("nc", at))))

    def power(self, name, at):
        self.power_count += 1
        self.place(name, "#PWR%02d" % self.power_count, name, at[0], at[1])

    def flag(self, at):
        self.flag_count += 1
        self.place("PWR_FLAG", "#FLG%02d" % self.flag_count, "PWR_FLAG",
                   at[0], at[1])

    def text(self, body, at, size=1.27):
        self.items.append(
            "  (text %s (exclude_from_sim no) (at %s %s 0) (effects (font "
            "(size %s %s)) (justify left bottom)) (uuid %s))"
            % (quote(body), fmt(at[0]), fmt(at[1]), fmt(size), fmt(size),
               quote(uid("text", body, at))))

    def box(self, x1, y1, x2, y2):
        self.items.append(
            "  (rectangle (start %s %s) (end %s %s) (stroke (width 0) "
            "(type dash)) (fill (type none)) (uuid %s))"
            % (fmt(x1), fmt(y1), fmt(x2), fmt(y2),
               quote(uid("box", x1, y1, x2, y2))))

    # a pin, a stub of `length` grid units towards `side`, and what is there
    def stub(self, pin, side, length=2):
        dx, dy = {"left": (-1, 0), "right": (1, 0), "up": (0, -1),
                  "down": (0, 1)}[side]
        end = (pin[0] + dx * length * G, pin[1] + dy * length * G)
        self.wire(pin, end)
        return end

    def net(self, pin, side, name, length=2):
        self.label(name, self.stub(pin, side, length), side)

    def supply(self, pin, side, name, length=2):
        self.power(name, self.stub(pin, side, length))

    def render(self):
        symbols = []
        for name in self.used:
            block = LIBRARY[name][0].replace(
                '(symbol "%s"' % name, '(symbol "%s:%s"' % (LIB, name), 1)
            symbols.append("    " + block.replace("\n", "\n  "))
        return "\n".join(
            [
                "(kicad_sch (version 20231120) (generator \"usb-status-lamp\")"
                " (generator_version \"8.0\")",
                "  (uuid %s)" % quote(ROOT_UUID),
                '  (paper "A4")',
                "  (title_block",
                '    (title "usb-status-lamp")',
                '    (date "2026-12-13")',
                '    (rev "0.1")',
                '    (comment 1 "USB HID status lamp: CH552E + WS2812-type RGB LED")',
                '    (comment 2 "License: CERN-OHL-P-2.0")',
                "  )",
                "  (lib_symbols",
                "\n".join(symbols),
                "  )",
            ]
            + self.items
            + [
                '  (sheet_instances (path "/" (page "1")))',
                ")",
                "",
            ]
        )


# ---- the circuit ------------------------------------------------------------

def build():
    s = Schematic()

    def at(column, row):
        return (column * G, row * G)

    # -- USB plug ------------------------------------------------------------
    s.box(*at(18, 44), *at(72, 96))
    s.text("USB plug (board edge) and ESD protection", at(19, 47), 1.6)
    # J1 and JP1 are copper only: nothing to buy, nothing to place
    j1 = s.place("USB_A_Plug_PCB", "J1", "USB_A_Plug", *at(30, 70),
                 in_bom=False)
    s.net(j1["2"], "right", "D-", 3)
    s.net(j1["3"], "right", "D+", 3)
    s.supply(j1["1"], "right", "+5V", 3)
    gnd_corner = s.stub(j1["4"], "right", 3)
    s.power("GND", s.stub(gnd_corner, "down", 2))

    # The plug is where the power comes from: these flags tell the rule
    # check that the two supply nets are driven.
    flag_5v = at(24, 88)
    s.power("+5V", flag_5v)
    s.flag(s.stub(flag_5v, "right", 8))
    flag_gnd = at(46, 88)
    s.power("GND", flag_gnd)
    s.flag(s.stub(flag_gnd, "right", 8))

    # -- ESD -----------------------------------------------------------------
    # On the board each data line runs straight through its pair of pins:
    # D+ through 1 and 6 (I/O1), D- through 3 and 4 (I/O2).
    u2 = s.place("USBLC6-2SC6", "U2", "USBLC6-2SC6", *at(58, 70),
                 fields={"LCSC": "C7519", "MPN": "USBLC6-2SC6"})
    s.net(u2["1"], "left", "D+")
    s.net(u2["6"], "right", "D+")
    s.net(u2["3"], "left", "D-")
    s.net(u2["4"], "right", "D-")
    s.supply(u2["5"], "up", "+5V")
    s.supply(u2["2"], "down", "GND")
    # bypass for the clamp: on the board it sits right at U2 pin 5
    c4 = s.place("C", "C4", "100nF", *at(66, 86),
                 footprint="Capacitor_SMD:C_0402_1005Metric",
                 fields={"LCSC": "C1525", "MPN": "CL05B104KO5NNNC"})
    s.supply(c4["1"], "up", "+5V", 1)
    s.supply(c4["2"], "down", "GND", 1)

    # -- MCU -----------------------------------------------------------------
    s.box(*at(76, 44), *at(134, 96))
    s.text("MCU: USB full speed without a crystal, 5 V supply", at(77, 47), 1.6)
    u1 = s.place("CH552E", "U1", "CH552E", *at(106, 72),
                 fields={"LCSC": "C967938", "MPN": "CH552E"})
    s.net(u1["6"], "left", "D+", 3)
    s.net(u1["7"], "left", "D-", 3)
    s.no_connect(u1["5"])   # RST: internal pull-down, reset input unused
    s.no_connect(u1["1"])   # P1.4
    s.no_connect(u1["2"])   # P1.5
    s.no_connect(u1["3"])   # P1.6
    s.net(u1["4"], "right", "LED_DIN", 3)
    s.supply(u1["8"], "down", "GND")

    # VCC with its capacitor
    vcc_top = s.stub(u1["9"], "up", 2)
    s.wire(vcc_top, (vcc_top[0], vcc_top[1] - 2 * G))
    s.power("+5V", (vcc_top[0], vcc_top[1] - 2 * G))
    c1 = s.place("C", "C1", "1uF", vcc_top[0] - 20 * G, vcc_top[1] + 3 * G,
                 footprint="Capacitor_SMD:C_0402_1005Metric",
                 fields={"LCSC": "C52923", "MPN": "CL05A105KA5NQNC"})
    s.wire(vcc_top, c1["1"])
    s.junction(vcc_top)
    s.supply(c1["2"], "down", "GND", 1)

    # V33: output of the internal 3.3 V regulator, needs its capacitor
    v33_top = s.stub(u1["10"], "up", 2)
    c2 = s.place("C", "C2", "100nF", v33_top[0] + 16 * G, v33_top[1] + 3 * G,
                 footprint="Capacitor_SMD:C_0402_1005Metric",
                 fields={"LCSC": "C1525", "MPN": "CL05B104KO5NNNC"})
    v33_mid = (v33_top[0] + 4 * G, v33_top[1])
    s.wire(v33_top, v33_mid)
    s.wire(v33_mid, c2["1"])
    s.label("V33", v33_mid, "up")
    s.supply(c2["2"], "down", "GND", 1)

    # -- bootloader pads -----------------------------------------------------
    s.box(*at(76, 100), *at(134, 126))
    s.text("Bootloader: D+ pulled to V33 at power-up", at(77, 103), 1.6)
    s.text("Bridge JP1 while plugging in. Not needed for a blank chip,",
           at(77, 122))
    s.text("nor after `usb-status-lamp bootloader`.", at(77, 124))
    # 4.7k, not the 10k often seen: against the host's 15k pull-down on D+
    # it has to lift the pin above the CH552's input-high level (1.9 V)
    # with V33 at its minimum; 10k only reaches 1.88 V there.
    r1 = s.place("R", "R1", "4.7k", *at(98, 112),
                 footprint="Resistor_SMD:R_0402_1005Metric",
                 fields={"LCSC": "C25900", "MPN": "0402WGF4701TCE"})
    s.net(r1["1"], "up", "D+", 1)
    jp1 = s.place("BootPads", "JP1", "BOOT", *at(110, 117),
                  ref_at=(-2 * G, 2 * G), value_at=(-2 * G, -2 * G),
                  in_bom=False)
    boot_corner = (r1["2"][0], jp1["1"][1])
    boot_mid = (boot_corner[0] + 1 * G, boot_corner[1])
    s.wire(r1["2"], boot_corner)
    s.wire(boot_corner, boot_mid)
    s.wire(boot_mid, jp1["1"])
    s.label("BOOT", boot_mid, "right")
    s.net(jp1["2"], "right", "V33", 3)

    # -- LED -----------------------------------------------------------------
    s.box(*at(138, 44), *at(184, 96))
    s.text("Status LED", at(139, 47), 1.6)
    # Rated for a supply of up to 5.5 V, the most a USB port may deliver
    # (the WS2812B-2020 stops at 5.3 V).
    d1 = s.place("WS2812B-2020", "D1", "XL-2020RGBC-WS2812B", *at(158, 72),
                 fields={"LCSC": "C5349955", "MPN": "XL-2020RGBC-2812B"})
    s.net(d1["3"], "left", "LED_DIN", 3)
    s.no_connect(d1["1"])   # DOUT: one LED only
    s.supply(d1["2"], "down", "GND")
    vdd_top = s.stub(d1["4"], "up", 2)
    s.wire(vdd_top, (vdd_top[0], vdd_top[1] - 2 * G))
    s.power("+5V", (vdd_top[0], vdd_top[1] - 2 * G))
    c3 = s.place("C", "C3", "100nF", vdd_top[0] + 12 * G, vdd_top[1] + 3 * G,
                 footprint="Capacitor_SMD:C_0402_1005Metric",
                 fields={"LCSC": "C1525", "MPN": "CL05B104KO5NNNC"})
    s.wire(vdd_top, c3["1"])
    s.junction(vdd_top)
    s.supply(c3["2"], "down", "GND", 1)

    s.text("usb-status-lamp: the state of a machine as one coloured light.",
           at(18, 36), 2.0)
    s.text("USB VID/PID, colours and timing live in the firmware "
           "(firmware/src/config.h).", at(18, 40))
    return s.render()


if __name__ == "__main__":
    path = sys.argv[1] if len(sys.argv) > 1 else OUT
    with open(path, "w") as handle:
        handle.write(build())
    print("wrote", os.path.normpath(path))
