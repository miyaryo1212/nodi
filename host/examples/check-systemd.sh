#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Example check for `usb-status-lamp run --check ...`.
#
# Contract: print one line saying what to show, written like the arguments
# of `usb-status-lamp set`, and exit 0. For example:
#
#     ok                              a preset (usb-status-lamp presets)
#     error blink                     a preset with another pattern
#     ansi 2 --pattern breathe        an ANSI colour (usb-status-lamp colors)
#     rgb FF8000 --brightness high    any colour
#
# If the script prints nothing useful or exits non-zero, nothing is written
# to the lamp, and the lamp shows "unknown" by itself once its timeout is
# over.
#
# This one turns systemd's overall state into a preset. Copy it and add
# your own checks (disk space, RAID, backups, ...) above the final case:
# print what to show and `exit 0` as soon as something is worth showing.

state=$(systemctl is-system-running 2>/dev/null)

case "$state" in
    running)
        echo ok
        ;;
    degraded)
        # at least one unit failed: `systemctl --failed` lists them
        echo error
        ;;
    initializing | starting)
        echo busy
        ;;
    stopping)
        echo attention
        ;;
    maintenance)
        # rescue or emergency mode
        echo maintenance
        ;;
    *)
        # offline, unknown, or systemctl itself failed
        exit 1
        ;;
esac
