#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Example check for `usb-status-lamp run --check ...`.
#
# Contract: print one line, "<color>[:<mode>]", and exit 0. If the script
# prints nothing useful or exits non-zero, nothing is written to the lamp,
# and the lamp shows "unknown" by itself once its timeout is over.
#
# colors: off green blue yellow red purple cyan white orange
# modes:  solid (default) blink fast breathe
#
# This one turns systemd's overall state into a colour. Copy it and add
# your own checks (disk space, RAID, backups, ...) above the final case:
# print the colour and `exit 0` as soon as something is worth showing.

state=$(systemctl is-system-running 2>/dev/null)

case "$state" in
    running)
        echo green
        ;;
    degraded)
        # at least one unit failed: `systemctl --failed` lists them
        echo red
        ;;
    initializing | starting)
        echo blue:breathe
        ;;
    stopping)
        echo yellow:blink
        ;;
    maintenance)
        echo yellow
        ;;
    *)
        # offline, unknown, or systemctl itself failed
        exit 1
        ;;
esac
