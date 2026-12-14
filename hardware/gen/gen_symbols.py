#!/usr/bin/env python3
# SPDX-License-Identifier: CERN-OHL-P-2.0
"""Write hardware/lib/usb-status-lamp.kicad_sym.

Every symbol the schematic uses lives in this one project library, so the
project does not depend on a particular version of KiCad's stock libraries.
The file is written in the KiCad 8 format; `kicad-cli sym upgrade` brings it
to the format of the installed version (see hardware/Makefile).
"""

import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "lib", "usb-status-lamp.kicad_sym")

FONT = "(effects (font (size 1.27 1.27)))"
HIDDEN = "(effects (font (size 1.27 1.27)) hide)"


def prop(name, value, x=0.0, y=0.0, angle=0, hidden=False, justify=None):
    effects = "(effects (font (size 1.27 1.27))"
    if justify:
        effects += " (justify %s)" % justify
    if hidden:
        effects += " hide"
    effects += ")"
    value = value.replace("\\", "\\\\").replace('"', '\\"')
    return '    (property "%s" "%s" (at %g %g %d) %s)' % (
        name, value, x, y, angle, effects)


def pin(kind, x, y, angle, length, name, number):
    return (
        '      (pin %s line (at %g %g %d) (length %g) (name "%s" %s) '
        '(number "%s" %s))'
        % (kind, x, y, angle, length, name, FONT, number, FONT)
    )


def rect(x1, y1, x2, y2, fill="background"):
    return (
        "      (rectangle (start %g %g) (end %g %g) (stroke (width 0.254) "
        "(type default)) (fill (type %s)))" % (x1, y1, x2, y2, fill)
    )


def line(points, width=0.254):
    pts = " ".join("(xy %g %g)" % p for p in points)
    return (
        "      (polyline (pts %s) (stroke (width %g) (type default)) "
        "(fill (type none)))" % (pts, width)
    )


def symbol(name, ref, value, description, graphics, pins, footprint="",
           datasheet="~", power=False, pin_names_offset=1.016,
           hide_pin_numbers=False, hide_pin_names=False, ref_at=(0, 0),
           value_at=(0, 0), extra_props=(), in_bom=True):
    out = ['  (symbol "%s"' % name]
    if power:
        out.append("    (power)")
    if hide_pin_numbers:
        out.append("    (pin_numbers hide)")
    out.append(
        "    (pin_names (offset %g)%s)"
        % (pin_names_offset, " hide" if hide_pin_names else "")
    )
    out.append("    (exclude_from_sim no) (in_bom %s) (on_board %s)"
               % (("no", "no") if power
                  else ("yes" if in_bom else "no", "yes")))
    out.append(prop("Reference", ref, ref_at[0], ref_at[1], hidden=power,
                    justify="left" if not power else None))
    out.append(prop("Value", value, value_at[0], value_at[1],
                    justify="left" if not power else None))
    out.append(prop("Footprint", footprint, hidden=True))
    out.append(prop("Datasheet", datasheet, hidden=True))
    out.append(prop("Description", description, hidden=True))
    for key, val in extra_props:
        out.append(prop(key, val, hidden=True))
    out.append('    (symbol "%s_0_1"' % name)
    out.extend(graphics)
    out.append("    )")
    out.append('    (symbol "%s_1_1"' % name)
    out.extend(pins)
    out.append("    )")
    out.append("  )")
    return "\n".join(out)


def build():
    symbols = []

    # ---- CH552E ---------------------------------------------------------
    symbols.append(symbol(
        "CH552E", "U", "CH552E",
        "WCH CH552E, 8-bit USB device MCU (E8051), 16 KB flash, MSOP-10",
        [rect(-12.7, 10.16, 12.7, -10.16)],
        [
            pin("power_in", -2.54, 12.7, 270, 2.54, "VCC", "9"),
            pin("power_out", 2.54, 12.7, 270, 2.54, "V33", "10"),
            pin("power_in", 0, -12.7, 90, 2.54, "GND", "8"),
            pin("bidirectional", -15.24, 5.08, 0, 2.54, "P3.6/UDP", "6"),
            pin("bidirectional", -15.24, 2.54, 0, 2.54, "P3.7/UDM", "7"),
            pin("input", -15.24, -5.08, 0, 2.54, "RST", "5"),
            pin("bidirectional", 15.24, 5.08, 180, 2.54, "P1.4", "1"),
            pin("bidirectional", 15.24, 2.54, 180, 2.54, "P1.5", "2"),
            pin("bidirectional", 15.24, 0, 180, 2.54, "P1.6", "3"),
            pin("bidirectional", 15.24, -2.54, 180, 2.54, "P1.7", "4"),
        ],
        footprint="Package_SO:MSOP-10_3x3mm_P0.5mm",
        datasheet="https://www.wch-ic.com/downloads/CH552DS1_PDF.html",
        ref_at=(-12.7, 11.43), value_at=(-12.7, -11.43),
    ))

    # ---- USB-A plug made of the board edge ------------------------------
    symbols.append(symbol(
        "USB_A_Plug_PCB", "J", "USB_A_Plug",
        "USB 2.0 type A plug formed by the edge of a 1.6 mm board (with a shim under it)",
        [rect(-7.62, 6.35, 5.08, -6.35)],
        [
            pin("passive", 7.62, 3.81, 180, 2.54, "VBUS", "1"),
            pin("passive", 7.62, 1.27, 180, 2.54, "D-", "2"),
            pin("passive", 7.62, -1.27, 180, 2.54, "D+", "3"),
            pin("passive", 7.62, -3.81, 180, 2.54, "GND", "4"),
        ],
        footprint="usb-status-lamp:USB_A_Plug_PCB_Edge_1.6mm", in_bom=False,
        ref_at=(-7.62, 7.62), value_at=(-7.62, -7.62),
    ))

    # ---- USBLC6-2SC6 ----------------------------------------------------
    symbols.append(symbol(
        "USBLC6-2SC6", "U", "USBLC6-2SC6",
        "ESD protection for one USB 2.0 port (two lines and VBUS), SOT-23-6",
        [rect(-7.62, 7.62, 7.62, -7.62)],
        [
            pin("passive", 0, 10.16, 270, 2.54, "VBUS", "5"),
            pin("passive", 0, -10.16, 90, 2.54, "GND", "2"),
            pin("passive", -10.16, 2.54, 0, 2.54, "I/O1", "1"),
            pin("passive", 10.16, 2.54, 180, 2.54, "I/O1", "6"),
            pin("passive", -10.16, -2.54, 0, 2.54, "I/O2", "3"),
            pin("passive", 10.16, -2.54, 180, 2.54, "I/O2", "4"),
        ],
        footprint="Package_TO_SOT_SMD:SOT-23-6",
        datasheet="https://www.st.com/resource/en/datasheet/usblc6-2.pdf",
        ref_at=(-7.62, 8.89), value_at=(1.27, -8.89),
    ))

    # ---- RGB LED with WS2812-type driver, 2020 size --------------------
    symbols.append(symbol(
        "WS2812B-2020", "D", "XL-2020RGBC-WS2812B",
        "RGB LED with integrated WS2812-type driver, 2.0 x 2.0 mm, "
        "supply 3.5 to 5.5 V",
        [rect(-7.62, 7.62, 7.62, -7.62)],
        [
            pin("power_in", 0, 10.16, 270, 2.54, "VDD", "4"),
            pin("power_in", 0, -10.16, 90, 2.54, "VSS", "2"),
            pin("input", -10.16, 0, 0, 2.54, "DIN", "3"),
            pin("output", 10.16, 0, 180, 2.54, "DOUT", "1"),
        ],
        footprint="usb-status-lamp:LED_XL-2020RGBC_2.0x2.0mm",
        datasheet="https://www.lcsc.com/product-detail/C5349955.html",
        ref_at=(-7.62, 8.89), value_at=(1.27, -8.89),
    ))

    # ---- passives -------------------------------------------------------
    symbols.append(symbol(
        "C", "C", "C", "Capacitor",
        [line([(-2.032, 0.762), (2.032, 0.762)], 0.508),
         line([(-2.032, -0.762), (2.032, -0.762)], 0.508)],
        [
            pin("passive", 0, 3.81, 270, 3.048, "~", "1"),
            pin("passive", 0, -3.81, 90, 3.048, "~", "2"),
        ],
        pin_names_offset=0.254, hide_pin_numbers=True, hide_pin_names=True,
        ref_at=(2.54, 1.27), value_at=(2.54, -1.27),
    ))
    symbols.append(symbol(
        "R", "R", "R", "Resistor",
        [rect(-1.016, 2.54, 1.016, -2.54, fill="none")],
        [
            pin("passive", 0, 3.81, 270, 1.27, "~", "1"),
            pin("passive", 0, -3.81, 90, 1.27, "~", "2"),
        ],
        pin_names_offset=0, hide_pin_numbers=True, hide_pin_names=True,
        ref_at=(2.54, 1.27), value_at=(2.54, -1.27),
    ))
    symbols.append(symbol(
        "BootPads", "JP", "BOOT",
        "Two bare pads, normally open; bridge them to connect",
        [line([(-2.54, 0), (-0.762, 0)]), line([(0.762, 0), (2.54, 0)]),
         line([(-0.762, 1.016), (-0.762, -1.016)], 0.508),
         line([(0.762, 1.016), (0.762, -1.016)], 0.508)],
        [
            pin("passive", -5.08, 0, 0, 2.54, "A", "1"),
            pin("passive", 5.08, 0, 180, 2.54, "B", "2"),
        ],
        footprint="usb-status-lamp:BootPads_P1.0mm", in_bom=False,
        pin_names_offset=0, hide_pin_numbers=True, hide_pin_names=True,
        ref_at=(-2.54, 2.54), value_at=(-2.54, -2.54),
    ))

    # ---- power ----------------------------------------------------------
    symbols.append(symbol(
        "+5V", "#PWR", "+5V", 'Power symbol: global net +5V (USB VBUS)',
        [line([(0, 0), (0, 1.27)], 0), line([(-0.762, 1.27), (0, 2.54),
                                              (0.762, 1.27)], 0)],
        [pin("power_in", 0, 0, 90, 0, "+5V", "1")],
        power=True, pin_names_offset=0, hide_pin_numbers=True,
        hide_pin_names=True, ref_at=(0, -3.81), value_at=(0, 3.81),
    ))
    symbols.append(symbol(
        "GND", "#PWR", "GND", 'Power symbol: global net GND',
        [line([(0, 0), (0, -1.27), (1.27, -1.27), (0, -2.54),
               (-1.27, -1.27), (0, -1.27)], 0)],
        [pin("power_in", 0, 0, 270, 0, "GND", "1")],
        power=True, pin_names_offset=0, hide_pin_numbers=True,
        hide_pin_names=True, ref_at=(0, -6.35), value_at=(0, -3.81),
    ))
    symbols.append(symbol(
        "PWR_FLAG", "#FLG", "PWR_FLAG",
        "Tells the electrical rule check that this net is powered",
        [line([(0, 0), (0, 1.27), (-1.016, 1.905), (0, 2.54),
               (1.016, 1.905), (0, 1.27)], 0)],
        [pin("power_out", 0, 0, 90, 0, "pwr", "1")],
        power=True, pin_names_offset=0, hide_pin_numbers=True,
        hide_pin_names=True, ref_at=(0, 1.905), value_at=(0, 3.81),
    ))

    return (
        '(kicad_symbol_lib (version 20231120) (generator "usb-status-lamp")'
        ' (generator_version "8.0")\n' + "\n".join(symbols) + "\n)\n"
    )


if __name__ == "__main__":
    text = build()
    path = sys.argv[1] if len(sys.argv) > 1 else OUT
    with open(path, "w") as handle:
        handle.write(text)
    print("wrote", os.path.normpath(path))
