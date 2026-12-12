#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""usb-status-lamp: drive the USB status lamp from Linux through /dev/hidraw.

One file, standard library only (Python 3.8+).

    usb-status-lamp set ok
    usb-status-lamp set 4
    usb-status-lamp patterns
    usb-status-lamp status
    usb-status-lamp run --check /usr/local/lib/usb-status-lamp/check-systemd.sh

The protocol is described in docs/protocol.md. The pattern table below must
match PATTERN_TABLE in firmware/src/config.h (the tests compare them).
"""

import argparse
import fcntl
import glob
import os
import shlex
import signal
import subprocess
import sys
import time

__version__ = "0.2.0"

# pid.codes test PID: not unique. The name is checked as well.
USB_VID = 0x1209
USB_PID = 0x0001
PRODUCT_NAME = "USB Status Lamp"

PROTOCOL_VERSION = 2

# The lamp shows patterns: a colour and a way of lighting it. The host
# writes the number of a pattern; the table itself lives in the firmware.
# (number, name, colour, mode, meaning)
PATTERNS = [
    (0x00, "off", "off", "solid", "dark"),
    (0x01, "ok", "green", "solid", "all is well"),
    (0x02, "maintenance", "blue", "solid", "being worked on"),
    (0x03, "warning", "yellow", "solid", "worth a look"),
    (0x04, "error", "red", "solid", "something failed"),
    (0x05, "critical", "red", "fast", "needs someone now"),
    (0x06, "attention", "yellow", "blink", "needs someone soon"),
    (0x07, "busy", "blue", "breathe", "update or backup running"),
    (0x08, "standby", "green", "breathe", "idle, waiting"),
    (0xFE, "boot", "white", "breathe",
     "no word from the host yet (the lamp shows this by itself)"),
    (0xFF, "unknown", "purple", "blink",
     "the host went quiet (the lamp shows this by itself)"),
]
MODES = ("solid", "blink", "fast", "breathe")
PATTERN_BOOT = 0xFE
PATTERN_UNKNOWN = 0xFF

OUTPUT_REPORT_SIZE = 1
FEATURE_REPORT_SIZE = 8
FEAT_STATE = 0
FEAT_SHOWN = 1
FEAT_FLAGS = 2
FEAT_BRIGHTNESS = 3
FEAT_TIMEOUT_L = 4
FEAT_TIMEOUT_H = 5
FEAT_PROTOCOL = 6
FEAT_COMMAND = 7
FLAG_STALE = 0x01
FLAG_BOOT = 0x02
FLAG_UNDEFINED = 0x04
BOOTLOADER_MAGIC = (0x07, 0xB0)  # bytes 6 and 7 of a Feature report


class LampError(Exception):
    """Something the user should be told in one line."""


# --------------------------------------------------------------------------
# pattern number <-> text


def appearance(color, mode):
    """What a pattern looks like, as one word: 'green', 'red-fast'."""
    if mode == "solid" or color == "off":
        return color
    return "%s-%s" % (color, mode)


def _word(text):
    """'red:fast', 'red fast', 'Red_Fast' and 'red-fast' are one word."""
    return "-".join(
        text.lower().replace(":", " ").replace("_", " ").replace("-", " ")
        .split()
    )


def _names():
    """Everything a pattern can be called -> its number.

    A pattern has a name for what it means ('ok') and can also be called
    by what it looks like ('green', 'red-fast'). When two patterns look
    the same, the look refers to the one with the lower number.
    """
    names = {}
    for number, name, color, mode, _ in PATTERNS:
        names.setdefault(_word(appearance(color, mode)), number)
    for number, name, color, mode, _ in PATTERNS:
        names[_word(name)] = number
    return names


def find_pattern(number):
    for row in PATTERNS:
        if row[0] == number:
            return row
    return None


def parse_state(text):
    """Turn 'ok', 'green', 'red-fast', 'red:fast', '4' or '0x04' into a
    pattern number."""
    text = text.strip()
    try:
        number = int(text, 0)
    except ValueError:
        number = None
    if number is not None:
        if not 0 <= number <= 255:
            raise LampError("pattern number %s is out of range 0..255" % text)
        return number
    word = _word(text)
    names = _names()
    if word not in names:
        raise LampError(
            "unknown pattern %r (known: %s; or a number 0..255)"
            % (text, ", ".join(row[1] for row in PATTERNS))
        )
    return names[word]


def describe_state(number):
    """'ok (1, green)', or '200 (not in the table)'."""
    row = find_pattern(number)
    if row is None:
        return "%d (not in the table)" % number
    return "%s (%d, %s)" % (row[1], number, appearance(row[2], row[3]))


# --------------------------------------------------------------------------
# hidraw


def _ioc(direction, kind, number, size):
    # asm-generic ioctl encoding (x86, ARM, RISC-V, ...). MIPS, PowerPC,
    # SPARC and Alpha encode it differently and are not supported here.
    return (direction << 30) | (size << 16) | (ord(kind) << 8) | number


def HIDIOCSFEATURE(length):
    return _ioc(3, "H", 0x06, length)


def HIDIOCGFEATURE(length):
    return _ioc(3, "H", 0x07, length)


class HidrawTransport:
    """The three things the lamp needs from a hidraw node.

    The device has no report IDs, so every buffer starts with a 0 byte that
    the kernel strips (write) or leaves alone (feature).
    """

    def __init__(self, path):
        self.path = path
        try:
            self.fd = os.open(path, os.O_RDWR | getattr(os, "O_CLOEXEC", 0))
        except PermissionError:
            raise LampError(
                "%s: permission denied (install the udev rule, or join the "
                "usb-status-lamp group; see host/README.md)" % path
            )
        except OSError as error:
            raise LampError("%s: %s" % (path, error.strerror))

    def close(self):
        if self.fd is not None:
            os.close(self.fd)
            self.fd = None

    def write_output(self, data):
        os.write(self.fd, b"\x00" + bytes(data))

    def get_feature(self, length):
        buffer = bytearray(1 + length)
        fcntl.ioctl(self.fd, HIDIOCGFEATURE(len(buffer)), buffer, True)
        return bytes(buffer[1:])

    def set_feature(self, data):
        buffer = b"\x00" + bytes(data)
        fcntl.ioctl(self.fd, HIDIOCSFEATURE(len(buffer)), buffer)


def find_devices(sys_root="/sys", dev_root="/dev"):
    """Return the hidraw paths of all lamps, sorted."""
    found = []
    wanted = "0003:%08X:%08X" % (USB_VID, USB_PID)
    pattern = os.path.join(sys_root, "class", "hidraw", "hidraw*")
    for entry in sorted(glob.glob(pattern)):
        props = {}
        try:
            with open(os.path.join(entry, "device", "uevent")) as handle:
                for line in handle:
                    key, _, value = line.strip().partition("=")
                    props[key] = value
        except OSError:
            continue
        if props.get("HID_ID", "").upper() != wanted:
            continue
        # The test PID is shared with other people's prototypes: check the
        # name too.
        if PRODUCT_NAME.lower() not in props.get("HID_NAME", "").lower():
            continue
        found.append(os.path.join(dev_root, os.path.basename(entry)))
    return found


def open_lamp(device=None):
    if device is None:
        device = os.environ.get("USB_STATUS_LAMP_DEVICE")
    if device is None:
        devices = find_devices()
        if not devices:
            raise LampError("no USB status lamp found")
        device = devices[0]
    return Lamp(HidrawTransport(device))


# --------------------------------------------------------------------------
# the lamp


class Status:
    def __init__(self, report):
        if len(report) < FEATURE_REPORT_SIZE:
            raise LampError("short feature report (%d bytes)" % len(report))
        self.state = report[FEAT_STATE]
        self.shown = report[FEAT_SHOWN]
        self.flags = report[FEAT_FLAGS]
        self.brightness = report[FEAT_BRIGHTNESS]
        self.timeout = report[FEAT_TIMEOUT_L] | (report[FEAT_TIMEOUT_H] << 8)
        self.protocol = report[FEAT_PROTOCOL]

    @property
    def stale(self):
        return bool(self.flags & FLAG_STALE)

    @property
    def waiting(self):
        return bool(self.flags & FLAG_BOOT)

    @property
    def undefined(self):
        return bool(self.flags & FLAG_UNDEFINED)

    def lines(self):
        if self.stale:
            note = ": no update for %d s" % self.timeout
        elif self.undefined:
            note = ": the last write is not a pattern this lamp knows"
        elif self.waiting:
            note = ": waiting for the first update"
        else:
            note = ""
        lines = [
            "showing:    %s%s" % (describe_state(self.shown), note),
            "last write: %s" % describe_state(self.state),
            "brightness: %d" % self.brightness,
            "timeout:    %s"
            % ("%d s" % self.timeout if self.timeout else "off"),
            "protocol:   %d" % self.protocol,
        ]
        if self.protocol != PROTOCOL_VERSION:
            lines.append(
                "note:       this tool speaks protocol %d; pattern numbers "
                "and names may not match the lamp" % PROTOCOL_VERSION
            )
        return lines


class Lamp:
    def __init__(self, transport):
        self.transport = transport

    def close(self):
        self.transport.close()

    def write_state(self, state):
        self.transport.write_output(bytes([state & 0xFF]))

    def status(self):
        return Status(self.transport.get_feature(FEATURE_REPORT_SIZE))

    def configure(self, brightness=None, timeout=None):
        """Change brightness and/or timeout, keeping the other one."""
        current = self.status()
        if brightness is None:
            brightness = current.brightness
        if timeout is None:
            timeout = current.timeout
        if not 0 <= brightness <= 255:
            raise LampError("brightness must be 0..255")
        if not 0 <= timeout <= 65535:
            raise LampError("timeout must be 0..65535 seconds")
        report = bytearray(FEATURE_REPORT_SIZE)
        report[FEAT_BRIGHTNESS] = brightness
        report[FEAT_TIMEOUT_L] = timeout & 0xFF
        report[FEAT_TIMEOUT_H] = timeout >> 8
        self.transport.set_feature(report)

    def enter_bootloader(self):
        current = self.status()
        report = bytearray(FEATURE_REPORT_SIZE)
        report[FEAT_BRIGHTNESS] = current.brightness
        report[FEAT_TIMEOUT_L] = current.timeout & 0xFF
        report[FEAT_TIMEOUT_H] = current.timeout >> 8
        report[FEAT_PROTOCOL], report[FEAT_COMMAND] = BOOTLOADER_MAGIC
        self.transport.set_feature(report)


# --------------------------------------------------------------------------
# run: ask a check command for the state, write it, repeat


def run_check(command, timeout):
    """Run the check command. Return the state it printed, or None."""
    try:
        result = subprocess.run(
            command,
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=timeout,
            universal_newlines=True,
        )
    except subprocess.TimeoutExpired:
        log("check timed out after %g s" % timeout)
        return None
    except OSError as error:
        log("check failed to start: %s" % error)
        return None
    if result.returncode != 0:
        log(
            "check exited with %d%s"
            % (result.returncode, _tail(result.stderr))
        )
        return None
    lines = result.stdout.strip().splitlines()
    if not lines:
        log("check printed nothing")
        return None
    try:
        return parse_state(lines[0])
    except LampError as error:
        log("check printed %r: %s" % (lines[0], error))
        return None


def _tail(text):
    text = text.strip()
    return ": " + text.splitlines()[-1] if text else ""


def log(message):
    print("usb-status-lamp: " + message, file=sys.stderr, flush=True)


class Runner:
    """The loop behind `usb-status-lamp run`.

    When the check fails, nothing is written. That is deliberate: the lamp
    then reaches its own timeout and shows "unknown", exactly as it does
    when this whole process (or the machine) hangs.
    """

    def __init__(
        self,
        check,
        interval=20.0,
        check_timeout=10.0,
        brightness=None,
        timeout=None,
        device=None,
        opener=open_lamp,
        sleep=time.sleep,
    ):
        self.check = check
        self.interval = interval
        self.check_timeout = check_timeout
        self.brightness = brightness
        self.timeout = timeout
        self.device = device
        self.opener = opener
        self.sleep = sleep
        self.lamp = None
        self.stopping = False
        self.last = None
        self.reported_missing = False

    def stop(self, *_):
        self.stopping = True

    def _connect(self):
        if self.lamp is not None:
            return True
        try:
            lamp = self.opener(self.device)
            if self.brightness is not None or self.timeout is not None:
                # the settings are volatile: apply them on every (re)connect
                lamp.configure(self.brightness, self.timeout)
        except (LampError, OSError) as error:
            if not self.reported_missing:
                log("%s; will keep trying" % error)
                self.reported_missing = True
            return False
        if self.reported_missing:
            log("lamp found")
            self.reported_missing = False
        self.lamp = lamp
        self.last = None
        return True

    def _disconnect(self, error):
        log("lost the lamp: %s" % error)
        try:
            self.lamp.close()
        except OSError:
            pass
        self.lamp = None

    def step(self):
        """One round: check, then write. Returns the pattern number
        written, or None."""
        state = run_check(self.check, self.check_timeout)
        if state is None or not self._connect():
            return None
        try:
            # Written every round even when unchanged: the write is what
            # tells the lamp that the host is alive.
            self.lamp.write_state(state)
        except OSError as error:
            self._disconnect(error)
            return None
        if state != self.last:
            log("pattern: %s" % describe_state(state))
            self.last = state
        return state

    def loop(self, exit_state=None):
        while not self.stopping:
            self.step()
            waited = 0.0
            while not self.stopping and waited < self.interval:
                pause = min(1.0, self.interval - waited)
                self.sleep(pause)
                waited += pause
        if exit_state is not None and self._connect():
            try:
                self.lamp.write_state(exit_state)
            except OSError:
                pass


# --------------------------------------------------------------------------
# command line


def build_parser():
    parser = argparse.ArgumentParser(
        prog="usb-status-lamp",
        description="Drive the USB status lamp through /dev/hidraw.",
    )
    parser.add_argument("--version", action="version", version=__version__)
    parser.add_argument(
        "-d",
        "--device",
        help="hidraw node (default: $USB_STATUS_LAMP_DEVICE, else search)",
    )
    sub = parser.add_subparsers(dest="command", metavar="COMMAND")
    sub.required = True

    p = sub.add_parser("list", help="list the lamps that are plugged in")

    p = sub.add_parser(
        "set",
        help="show a pattern",
        description="PATTERN is a name (%s), what a pattern looks like "
        "(green, red-fast, ...) or a number 0..255. See: usb-status-lamp "
        "patterns." % ", ".join(row[1] for row in PATTERNS),
    )
    p.add_argument("state", nargs="+", metavar="PATTERN")

    p = sub.add_parser("patterns", help="list the patterns this tool knows")

    p = sub.add_parser("off", help="same as: set off")

    p = sub.add_parser("status", help="read back what the lamp is doing")

    p = sub.add_parser("brightness", help="set the brightness (volatile)")
    p.add_argument("value", type=int, metavar="0..255")

    p = sub.add_parser(
        "timeout",
        help="seconds without an update before the lamp shows 'unknown' "
        "(0 = never; volatile)",
    )
    p.add_argument("seconds", type=int, metavar="SECONDS")

    p = sub.add_parser(
        "bootloader", help="restart the lamp into its USB bootloader"
    )

    p = sub.add_parser(
        "run",
        help="run a check command again and again and show what it prints",
        description="CHECK is run every INTERVAL seconds. It prints one "
        "line, a pattern name or number (for example 'ok' or '4'), and "
        "exits with 0. Anything else writes nothing, and the lamp shows "
        "'unknown' once its timeout is over.",
    )
    p.add_argument(
        "--check",
        required=True,
        metavar="CHECK",
        help="command to run (split like a shell would, but not run by one)",
    )
    p.add_argument("--interval", type=float, default=20.0, metavar="SECONDS")
    p.add_argument(
        "--check-timeout", type=float, default=10.0, metavar="SECONDS"
    )
    p.add_argument("--brightness", type=int, metavar="0..255")
    p.add_argument("--timeout", type=int, metavar="SECONDS")
    p.add_argument(
        "--exit-state",
        metavar="PATTERN",
        help="pattern to leave behind on SIGTERM/SIGINT (default: leave "
        "the last one; the lamp then shows 'unknown' after its timeout)",
    )
    return parser


def main(argv=None):
    args = build_parser().parse_args(argv)
    try:
        return dispatch(args)
    except LampError as error:
        log(str(error))
        return 1
    except OSError as error:
        log("device error: %s" % error)
        return 1


def dispatch(args):
    if args.command == "list":
        devices = find_devices()
        for path in devices:
            print(path)
        return 0 if devices else 1

    if args.command == "patterns":
        for number, name, color, mode, meaning in PATTERNS:
            print("%3d  0x%02X  %-12s %-14s %s"
                  % (number, number, name, appearance(color, mode), meaning))
        return 0

    if args.command == "run":
        return command_run(args)

    lamp = open_lamp(args.device)
    try:
        if args.command == "set":
            state = parse_state(" ".join(args.state))
            if find_pattern(state) is None:
                log("%d is not in this tool's table; the lamp shows "
                    "'unknown' unless its firmware has that row" % state)
            lamp.write_state(state)
        elif args.command == "off":
            lamp.write_state(0)
        elif args.command == "status":
            print("\n".join(lamp.status().lines()))
        elif args.command == "brightness":
            lamp.configure(brightness=args.value)
        elif args.command == "timeout":
            lamp.configure(timeout=args.seconds)
        elif args.command == "bootloader":
            lamp.enter_bootloader()
    finally:
        lamp.close()
    return 0


def command_run(args):
    check = shlex.split(args.check)
    if not check:
        raise LampError("--check is empty")
    if args.interval <= 0:
        raise LampError("--interval must be positive")
    if args.brightness is not None and not 0 <= args.brightness <= 255:
        raise LampError("--brightness must be 0..255")
    if args.timeout is not None and not 0 <= args.timeout <= 65535:
        raise LampError("--timeout must be 0..65535")
    exit_state = (
        parse_state(args.exit_state) if args.exit_state is not None else None
    )
    runner = Runner(
        check,
        interval=args.interval,
        check_timeout=args.check_timeout,
        brightness=args.brightness,
        timeout=args.timeout,
        device=args.device,
    )
    signal.signal(signal.SIGTERM, runner.stop)
    signal.signal(signal.SIGINT, runner.stop)
    runner.loop(exit_state)
    return 0


if __name__ == "__main__":
    sys.exit(main())
