#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Work out the WS2812 waveform from the assembler listing of ws2812.c and
check it against the LED's limits.

    python3 tools/ws2812_timing.py build/ws2812.rst [--markdown]

The listing gives every instruction between the labels ws2812_frame_start
and ws2812_frame_end with its bytes. The clock model is the one the CH552
datasheet gives for its core: an instruction that does not branch takes one
system clock per byte. The frame must therefore contain nothing but
non-branching instructions, which is checked. The pin changes at the end of
the instruction that writes it:

    setb LED        rising edge
    mov  LED, c     falling edge when the bit sent is 0
    clr  LED        falling edge (when the bit sent is 1)

This is arithmetic on the generated code, not a measurement.
"""

import argparse
import re
import sys

F_SYS = 16_000_000
OSC_TOLERANCE = 0.015   # internal oscillator, 23.64..24.36 MHz (datasheet 18.4)

# XL-2020RGBC-WS2812B, "Signal transmission definition" (ns)
LED = "XL-2020RGBC-WS2812B"
T0H_MAX = 470
T1H_MIN = 580
T1H_MAX = 1000
PERIOD_MIN = 1200
RESET_MIN = 80_000

# opcodes that may appear in the frame: first byte -> (name, length)
ALLOWED = {
    0x00: ("nop", 1),
    0xA2: ("mov c,bit", 2),
    0xD2: ("setb bit", 2),
    0xC2: ("clr bit", 2),
    0x92: ("mov bit,c", 2),
}


def read_frame(path):
    """[(opcode, operand bytes, text)] between the two labels."""
    rows = []
    inside = False
    with open(path) as handle:
        for line in handle:
            if "ws2812_frame_start:" in line and "__asm__" not in line:
                inside = True
                continue
            if "ws2812_frame_end:" in line and "__asm__" not in line:
                return rows
            if not inside:
                continue
            match = re.match(r"\s+([0-9A-F]{6})((?: [0-9A-F]{2})+)\s+\[\s*\d+\]\s+\d+\s+(.*)", line)
            if match:
                data = [int(byte, 16) for byte in match.group(2).split()]
                rows.append((data[0], data[1:], match.group(3).strip()))
    raise SystemExit("ws2812_frame_start / ws2812_frame_end not found in %s" % path)


def edges(rows, bit_cost=None):
    """Clock numbers of [(rise, fall if 0, fall if 1)] for every bit, and
    the total length. `bit_cost` overrides the clocks of the two-byte bit
    instructions (for the what-if rows)."""
    clock = 0
    bits = []
    current = None
    for opcode, operands, text in rows:
        if opcode not in ALLOWED:
            raise SystemExit("instruction not allowed inside the frame: %s" % text)
        name, length = ALLOWED[opcode]
        if len(operands) != length - 1:
            raise SystemExit("unexpected length: %s" % text)
        clock += length if (length == 1 or bit_cost is None) else bit_cost
        pin = operands and operands[0] == LED_PIN
        if name == "setb bit" and pin:
            if current:
                raise SystemExit("rising edge without a falling edge before it")
            current = [clock, None, None]
        elif name == "mov bit,c" and pin:
            current[1] = clock
        elif name == "clr bit" and pin:
            current[2] = clock
            bits.append(tuple(current))
            current = None
        elif name != "nop" and name != "mov c,bit":
            raise SystemExit("writes something that is not the LED pin: %s" % text)
    if current:
        raise SystemExit("frame ends with the pin high")
    return bits, clock


LED_PIN = None


def analyse(rows, pattern, bit_cost=None):
    """Min/max of the four times over all 24 bits for a data pattern
    (a function bit index -> 0/1). Times in clocks."""
    bits, _ = edges(rows, bit_cost)
    highs = {0: [], 1: []}
    lows = {0: [], 1: []}
    periods = []
    for index, (rise, fall0, fall1) in enumerate(bits):
        value = pattern(index)
        fall = fall1 if value else fall0
        highs[value].append(fall - rise)
        if index + 1 < len(bits):
            next_rise = bits[index + 1][0]
            lows[value].append(next_rise - fall)
            periods.append(next_rise - rise)
    return highs, lows, periods


def ns(clocks, factor=1.0):
    return clocks * 1e9 / F_SYS * factor


def main():
    global LED_PIN
    parser = argparse.ArgumentParser()
    parser.add_argument("listing")
    parser.add_argument("--markdown", action="store_true")
    args = parser.parse_args()

    rows = read_frame(args.listing)
    # the LED pin is the operand of the first setb
    LED_PIN = next(ops[0] for op, ops, _ in rows if op == 0xD2)
    bits, total = edges(rows)
    if len(bits) != 24:
        raise SystemExit("expected 24 bits, found %d" % len(bits))

    patterns = [
        ("all 0", lambda i: 0),
        ("all 1", lambda i: 1),
        ("0101...", lambda i: i & 1),
        ("1010...", lambda i: 1 - (i & 1)),
    ]
    problems = []
    lines = []
    slow, fast = 1 + OSC_TOLERANCE, 1 - OSC_TOLERANCE
    header = ("| data | T0H | T0L | T1H | T1L | period |\n"
              "|---|---|---|---|---|---|")
    lines.append(header)

    def span(values):
        if not values:
            return "-"
        low, high = min(values), max(values)
        text = "%g" % ns(low) if low == high else "%g..%g" % (ns(low), ns(high))
        return "%s ns (%s clocks)" % (text, low if low == high else "%d..%d" % (low, high))

    worst = {"t0h": 0, "t1h_min": 10**9, "t1h_max": 0, "period": 10**9}
    for name, pattern in patterns:
        highs, lows, periods = analyse(rows, pattern)
        lines.append("| %s | %s | %s | %s | %s | %s |" % (
            name, span(highs[0]), span(lows[0]), span(highs[1]), span(lows[1]),
            span(periods)))
        if highs[0]:
            worst["t0h"] = max(worst["t0h"], max(highs[0]))
        if highs[1]:
            worst["t1h_min"] = min(worst["t1h_min"], min(highs[1]))
            worst["t1h_max"] = max(worst["t1h_max"], max(highs[1]))
        worst["period"] = min(worst["period"], min(periods))

    # byte boundaries: the period from the last bit of a byte to the first
    # bit of the next, against the period inside a byte
    periods_all = [bits[i + 1][0] - bits[i][0] for i in range(23)]
    inside = {p for i, p in enumerate(periods_all) if i not in (7, 15)}
    boundary = {periods_all[7], periods_all[15]}
    lines.append("")
    lines.append("- bit period inside a byte: %s clocks; across the two byte "
                 "boundaries (bit 7 to 8, bit 15 to 16): %s clocks"
                 % (sorted(inside), sorted(boundary)))
    if inside != boundary or len(inside) != 1:
        problems.append("the bit period is not the same everywhere: %s inside "
                        "a byte, %s at the byte boundaries"
                        % (sorted(inside), sorted(boundary)))

    # limits, with the oscillator at both ends of its tolerance
    checks = [
        ("T0H", ns(worst["t0h"], slow), "<=", T0H_MAX),
        ("T1H", ns(worst["t1h_min"], fast), ">=", T1H_MIN),
        ("T1H", ns(worst["t1h_max"], slow), "<=", T1H_MAX),
        ("period", ns(worst["period"], fast), ">=", PERIOD_MIN),
    ]
    lines.append("- whole frame: %d clocks = %.1f us with interrupts off"
                 % (total, ns(total) / 1000))
    lines.append("")
    lines.append("| limit of the %s | worst case here (oscillator +-%.1f %%) | margin |"
                 % (LED, OSC_TOLERANCE * 100))
    lines.append("|---|---|---|")
    for name, value, relation, limit in checks:
        margin = (limit - value) if relation == "<=" else (value - limit)
        lines.append("| %s %s %d ns | %.0f ns | %.0f ns (%.1f clocks) |"
                     % (name, relation, limit, value, margin, margin / ns(1)))
        if margin < ns(1):
            problems.append("%s %s %d ns: only %.0f ns of margin"
                            % (name, relation, limit, margin))

    # what if the two-byte bit instructions do not take two clocks?
    lines.append("")
    lines.append("| if a bit instruction took | T0H | T1H | period |")
    lines.append("|---|---|---|---|")
    for cost in (1, 2, 3):
        highs, lows, periods = analyse(rows, lambda i: i & 1, cost)
        lines.append("| %d clock%s%s | %g ns | %g ns | %g ns |" % (
            cost, "" if cost == 1 else "s", " (the model)" if cost == 2 else "",
            ns(max(highs[0])), ns(min(highs[1])), ns(min(periods))))

    print("\n".join(lines) if args.markdown else
          "\n".join(line for line in lines))
    if problems:
        for problem in problems:
            print("PROBLEM: " + problem, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
