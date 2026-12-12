#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Estimate the deepest the stack can get, from the assembly SDCC wrote.

    python3 tools/stack_depth.py build/*.asm

For every function: the bytes it pushes itself, plus two bytes of return
address and the depth of whatever it calls. The worst case is the deepest
path from main() with the USB interrupt arriving at that moment (two bytes
of return address, then what the handler pushes and calls).

An estimate, to compare with the figure the firmware measures (the stack
line of `usb-status-lamp status`): calls into SDCC's library (multiply,
pointer access) are counted as their return address plus LIBRARY_GUESS
bytes, and inline assembly is assumed not to push.
"""

import re
import sys

LIBRARY_GUESS = 2  # bytes a library helper may push on top of its return address


def parse(paths):
    """function -> list of ('push'|'pop'|'call', target)"""
    functions = {}
    current = None
    for path in paths:
        with open(path) as handle:
            for line in handle:
                line = line.split(";")[0].rstrip()
                label = re.match(r"^(_\w+):", line)
                if label:
                    current = label.group(1)
                    functions[current] = []
                    continue
                if current is None:
                    continue
                parts = line.split()
                if not parts:
                    continue
                if parts[0] == "push":
                    functions[current].append(("push", None))
                elif parts[0] == "pop":
                    functions[current].append(("pop", None))
                elif parts[0] in ("lcall", "acall"):
                    functions[current].append(("call", parts[1]))
    return functions


def depth(name, functions, seen=()):
    """Most bytes on the stack while `name` runs, not counting its own
    return address."""
    if name not in functions:
        return LIBRARY_GUESS  # library helper
    if name in seen:
        raise SystemExit("recursion through %s" % name)
    level = 0
    worst = 0
    for kind, target in functions[name]:
        if kind == "push":
            level += 1
        elif kind == "pop":
            level -= 1
        else:
            worst = max(worst, level + 2 + depth(target, functions, seen + (name,)))
        worst = max(worst, level)
    return worst


def main():
    functions = parse(sys.argv[1:])
    if "_main" not in functions or "_usb_isr" not in functions:
        raise SystemExit("need the .asm files of main.c and usb.c")
    main_depth = depth("_main", functions)
    isr_depth = 2 + depth("_usb_isr", functions)
    print("deepest path from main():        %3d bytes" % main_depth)
    print("USB interrupt on top of that:    %3d bytes" % isr_depth)
    print("estimated worst case:            %3d bytes" % (main_depth + isr_depth))
    return 0


if __name__ == "__main__":
    sys.exit(main())
