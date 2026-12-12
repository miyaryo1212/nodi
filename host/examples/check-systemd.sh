#!/bin/sh
# SPDX-License-Identifier: MIT
#
# Example check for `usb-status-lamp run --check ...`.
#
# Contract: print one line, the name or number of a pattern, and exit 0. If
# the script prints nothing useful or exits non-zero, nothing is written to
# the lamp, and the lamp shows "unknown" by itself once its timeout is over.
#
# patterns (`usb-status-lamp patterns` lists them):
#   ok  maintenance  warning  error  critical  attention  busy  standby  off
#
# This one turns systemd's overall state into a pattern. Copy it and add
# your own checks (disk space, RAID, backups, ...) above the final case:
# print the pattern and `exit 0` as soon as something is worth showing.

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
