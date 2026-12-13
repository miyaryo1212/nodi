#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""usb-status-lamp: drive the USB status lamp from Linux through /dev/hidraw.

One file, standard library only (Python 3.8+).

    usb-status-lamp set ok
    usb-status-lamp set ansi 2 --pattern breathe --brightness high
    usb-status-lamp set rgb FF8000 --pattern double
    usb-status-lamp status
    usb-status-lamp run --check /usr/local/lib/usb-status-lamp/check-systemd.sh

The lamp takes a colour in one of two forms, each with a pattern and a
brightness: one of 16 ANSI colours (report 0x01) or an RGB value (report
0x02). The names "ok", "error" and so on are presets kept in this file, not
in the lamp. The protocol is described in docs/protocol.md; the constants
below must match firmware/src/protocol.h (the tests compare them).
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

__version__ = "0.3.0"

# pid.codes test PID: not unique. The name is checked as well.
USB_VID = 0x1209
USB_PID = 0x0001
PRODUCT_NAME = "USB Status Lamp"

PROTOCOL_VERSION = 3

REPORT_ID_ANSI = 0x01      # 2 bytes: ID, control + colour
REPORT_ID_RGB = 0x02       # 5 bytes: ID, control, R, G, B
REPORT_ID_FEATURE = 0x03   # 16 bytes, see FEAT_* below
ANSI_REPORT_SIZE = 2
RGB_REPORT_SIZE = 5
FEATURE_REPORT_SIZE = 16
# The Feature report only ever grows at the end. Firmware from before the
# stack figures sends this many bytes; what is missing is "not reported".
FEATURE_REPORT_MIN = 14

# Control field, the same in both modes: bit 7-6 pattern, bit 5-4 brightness.
# The position in each tuple is the value of the field.
PATTERNS = ("solid", "blink", "double", "breathe")
BRIGHTNESS = ("standard", "low", "high", "max")
BRIGHTNESS_PERCENT = (25, 10, 50, 100)  # of the brightness limit
CTRL_PATTERN_SHIFT = 6
CTRL_BRIGHTNESS_SHIFT = 4

# ANSI colour numbers. What each one looks like on the LED is decided by
# the palette in the firmware (firmware/src/config.h).
ANSI_COLORS = (
    "black", "red", "green", "yellow", "blue", "magenta", "cyan", "white",
    "bright-black", "bright-red", "bright-green", "bright-yellow",
    "bright-blue", "bright-magenta", "bright-cyan", "bright-white",
)
ANSI_ALIASES = {"off": 0, "gray": 8, "grey": 8}

# Presets: names for what a light means on this machine. They exist only
# here, on the host; the lamp just gets the colour, pattern and brightness.
# name: (ANSI colour, pattern, brightness, meaning)
PRESETS = {
    "off": ("black", "solid", "standard", "dark"),
    "ok": ("green", "solid", "standard", "all is well"),
    "maintenance": ("blue", "solid", "standard", "being worked on"),
    "warning": ("yellow", "solid", "standard", "worth a look"),
    "error": ("red", "solid", "standard", "something failed"),
    "critical": ("red", "double", "max", "needs someone now"),
    "attention": ("yellow", "blink", "standard", "needs someone soon"),
    "busy": ("blue", "breathe", "standard", "update or backup running"),
    "standby": ("green", "breathe", "standard", "idle, waiting"),
}

# Feature report (offsets include the Report ID at 0)
FEAT_ID = 0
FEAT_PROTOCOL = 1
FEAT_FLAGS = 2
FEAT_IGNORED = 3
FEAT_MODE = 4
FEAT_LAST = 5
FEAT_R = 6
FEAT_G = 7
FEAT_B = 8
FEAT_LIMIT = 9
FEAT_TIMEOUT_L = 10
FEAT_TIMEOUT_H = 11
FEAT_COMMAND_A = 12
FEAT_COMMAND_B = 13
FEAT_STACK_USED = 14
FEAT_STACK_TOTAL = 15
FLAG_STALE = 0x01
FLAG_BOOT = 0x02
FLAG_IGNORED = 0x04
FLAG_STACK_LOW = 0x08
BOOTLOADER_MAGIC = (0xB0, 0x07)  # the command bytes of a Feature report


class LampError(Exception):
    """Something the user should be told in one line."""


# --------------------------------------------------------------------------
# what to show


def _word(text):
    """'bright_red', 'Bright Red' and 'bright-red' are one word."""
    return "-".join(text.lower().replace("_", " ").replace("-", " ").split())


def _index(names, text, what):
    """A name from `names`, or its number, as the number."""
    word = _word(text)
    if word in names:
        return names.index(word)
    try:
        value = int(text, 0)
    except ValueError:
        raise LampError(
            "unknown %s %r (known: %s)" % (what, text, ", ".join(names))
        )
    if not 0 <= value < len(names):
        raise LampError(
            "%s %s is out of range 0..%d" % (what, text, len(names) - 1)
        )
    return value


def parse_color(text):
    word = _word(text)
    if word in ANSI_ALIASES:
        return ANSI_ALIASES[word]
    return _index(ANSI_COLORS, text, "ANSI colour")


def parse_rgb(words):
    """'FF8000', '#ff8000', '255,128,0' or three numbers -> (r, g, b)."""
    parts = " ".join(words).replace(",", " ").split()
    if len(parts) == 1:
        digits = parts[0].lstrip("#")
        if len(digits) == 6:
            try:
                value = int(digits, 16)
            except ValueError:
                value = None
            if value is not None:
                return (value >> 16, (value >> 8) & 0xFF, value & 0xFF)
    elif len(parts) == 3:
        try:
            rgb = tuple(int(part, 0) for part in parts)
        except ValueError:
            rgb = None
        if rgb is not None and all(0 <= channel <= 255 for channel in rgb):
            return rgb
    raise LampError(
        "expected an RGB colour like FF8000 or 255,128,0, got %r"
        % " ".join(words)
    )


class Light:
    """A colour (ANSI number or RGB), a pattern and a brightness."""

    def __init__(self, color=None, rgb=None, pattern=0, brightness=0):
        if (color is None) == (rgb is None):
            raise ValueError("give either an ANSI colour or an RGB value")
        self.color = color
        self.rgb = tuple(rgb) if rgb is not None else None
        self.pattern = pattern
        self.brightness = brightness

    def __eq__(self, other):
        return isinstance(other, Light) and self.report() == other.report()

    def __hash__(self):
        return hash(self.report())

    @property
    def control(self):
        return (self.pattern << CTRL_PATTERN_SHIFT) | (
            self.brightness << CTRL_BRIGHTNESS_SHIFT
        )

    def report(self):
        """The Output report, Report ID first."""
        if self.rgb is None:
            return bytes([REPORT_ID_ANSI, self.control | self.color])
        return bytes([REPORT_ID_RGB, self.control]) + bytes(self.rgb)

    def preset(self):
        """Name of the preset that is exactly this light, or None."""
        for name in PRESETS:
            if preset_light(name) == self:
                return name
        return None

    def describe(self):
        if self.rgb is None:
            what = "ansi %s (%d)" % (ANSI_COLORS[self.color], self.color)
        else:
            what = "rgb %02x%02x%02x" % self.rgb
        text = "%s, %s, %s" % (
            what, PATTERNS[self.pattern], BRIGHTNESS[self.brightness]
        )
        name = self.preset()
        return "%s: %s" % (name, text) if name else text


def preset_light(name):
    color, pattern, brightness, _ = PRESETS[name]
    return Light(
        color=ANSI_COLORS.index(color),
        pattern=PATTERNS.index(pattern),
        brightness=BRIGHTNESS.index(brightness),
    )


def light_from_report(mode, first, rgb):
    """Rebuild what was written from the lamp's Feature report."""
    pattern = first >> CTRL_PATTERN_SHIFT
    brightness = (first >> CTRL_BRIGHTNESS_SHIFT) & 3
    if mode == REPORT_ID_ANSI:
        return Light(color=first & 0x0F, pattern=pattern, brightness=brightness)
    if mode == REPORT_ID_RGB:
        return Light(rgb=rgb, pattern=pattern, brightness=brightness)
    return None


def make_light(words, pattern=None, brightness=None):
    """Turn the words of a `set` command into a Light.

        ok                      a preset
        ansi 2 | ansi green     an ANSI colour, by number or name
        green                   the same, without the word "ansi"
        rgb FF8000              an RGB colour

    A pattern and a brightness may follow as plain words ("ok breathe",
    "ansi 2 breathe high") or come from --pattern / --brightness; either
    way they replace what a preset says.
    """
    words = list(words)
    if not words:
        raise LampError("expected a preset, 'ansi <colour>' or 'rgb <colour>'")

    # trailing words that name a pattern or a brightness
    rest = []
    for word in words[1:]:
        name = _word(word)
        if name in PATTERNS:
            if pattern is not None:
                raise LampError("more than one pattern given")
            pattern = name
        elif name in BRIGHTNESS:
            if brightness is not None:
                raise LampError("more than one brightness given")
            brightness = name
        else:
            rest.append(word)

    kind = _word(words[0])
    if kind == "rgb":
        light = Light(rgb=parse_rgb(rest))
    elif kind == "ansi":
        if len(rest) != 1:
            raise LampError("expected one ANSI colour (0..15 or a name)")
        light = Light(color=parse_color(rest[0]))
    else:
        if rest:
            raise LampError("did not understand %r" % " ".join(rest))
        if kind in PRESETS:
            light = preset_light(kind)
        elif kind in ANSI_COLORS or kind in ANSI_ALIASES:
            light = Light(color=parse_color(kind))
        else:
            raise LampError(
                "unknown preset or colour %r (presets: %s; or 'ansi "
                "<colour>', 'rgb <RRGGBB>')" % (words[0], ", ".join(PRESETS))
            )

    if pattern is not None:
        light.pattern = _index(PATTERNS, pattern, "pattern")
    if brightness is not None:
        light.brightness = _index(BRIGHTNESS, brightness, "brightness")
    return light


class _QuietParser(argparse.ArgumentParser):
    def error(self, message):
        raise LampError(message)


def _light_arguments(parser):
    parser.add_argument("words", nargs="+", metavar="WHAT")
    parser.add_argument(
        "-p", "--pattern", metavar="PATTERN",
        help="%s (or 0..3)" % ", ".join(PATTERNS),
    )
    parser.add_argument(
        "-b", "--brightness", metavar="BRIGHTNESS",
        help="%s (or 0..3): %s %%%% of the brightness limit"
        % (", ".join(BRIGHTNESS), " / ".join(map(str, BRIGHTNESS_PERCENT))),
    )


def parse_light(text):
    """One line of text, written like the arguments of `set`."""
    parser = _QuietParser(add_help=False)
    _light_arguments(parser)
    try:
        tokens = shlex.split(text)
    except ValueError as error:
        raise LampError(str(error))
    if not tokens:
        raise LampError("expected a preset, 'ansi <colour>' or 'rgb <colour>'")
    args = parser.parse_args(tokens)
    return make_light(args.words, args.pattern, args.brightness)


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

    The device uses Report IDs, so every buffer starts with the ID, just as
    the reports are laid out in docs/protocol.md.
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

    def write_output(self, report):
        os.write(self.fd, bytes(report))

    def get_feature(self, report_id, length):
        buffer = bytearray(length)
        buffer[0] = report_id
        count = fcntl.ioctl(self.fd, HIDIOCGFEATURE(length), buffer, True)
        return bytes(buffer[:count])

    def set_feature(self, report):
        fcntl.ioctl(self.fd, HIDIOCSFEATURE(len(report)), bytes(report))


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


def choose_device(device=None, devices=None):
    """The hidraw path to use: the one given, else $USB_STATUS_LAMP_DEVICE,
    else the only lamp plugged in. With several lamps there is no telling
    which one is meant, so one has to be named."""
    if device is None:
        device = os.environ.get("USB_STATUS_LAMP_DEVICE")
    if device is not None:
        return device
    if devices is None:
        devices = find_devices()
    if not devices:
        raise LampError("no USB status lamp found")
    if len(devices) > 1:
        raise LampError(
            "%d USB status lamps found (%s): say which one with -d or "
            "$USB_STATUS_LAMP_DEVICE" % (len(devices), ", ".join(devices))
        )
    return devices[0]


def open_lamp(device=None):
    return Lamp(HidrawTransport(choose_device(device)))


# --------------------------------------------------------------------------
# the lamp


class Status:
    def __init__(self, report):
        if (len(report) < FEATURE_REPORT_MIN
                or report[FEAT_ID] != REPORT_ID_FEATURE):
            raise LampError(
                "unexpected feature report (%d bytes): is the lamp's "
                "firmware older than this tool?" % len(report)
            )
        self.protocol = report[FEAT_PROTOCOL]
        self.flags = report[FEAT_FLAGS]
        self.ignored = report[FEAT_IGNORED]
        self.mode = report[FEAT_MODE]
        self.last = report[FEAT_LAST]
        self.rgb = (report[FEAT_R], report[FEAT_G], report[FEAT_B])
        self.limit = report[FEAT_LIMIT]
        self.timeout = report[FEAT_TIMEOUT_L] | (report[FEAT_TIMEOUT_H] << 8)
        # most stack the firmware has ever used, and how much there is;
        # None from firmware that does not report it
        self.stack_used = self.stack_total = None
        if len(report) > FEAT_STACK_TOTAL:
            self.stack_used = report[FEAT_STACK_USED]
            self.stack_total = report[FEAT_STACK_TOTAL]

    @property
    def stack_low(self):
        return bool(self.flags & FLAG_STACK_LOW)

    @property
    def stale(self):
        return bool(self.flags & FLAG_STALE)

    @property
    def waiting(self):
        return bool(self.flags & FLAG_BOOT)

    @property
    def last_ignored(self):
        return bool(self.flags & FLAG_IGNORED)

    @property
    def written(self):
        """The last accepted write as a Light, or None."""
        return light_from_report(self.mode, self.last, self.rgb)

    def lines(self):
        if self.stale:
            showing = ('the lamp\'s own "unknown" display: no report for '
                       "%d s" % self.timeout)
        elif self.waiting:
            showing = ('the lamp\'s own "boot" display: waiting for the '
                       "first report")
        else:
            showing = "what was last written"
        written = self.written
        if written is None:
            last = "nothing yet"
        else:
            last = written.describe()
            if written.rgb is None:
                last += " -> LED colour %02x%02x%02x" % self.rgb
        lines = [
            "showing:          %s" % showing,
            "last write:       %s" % last,
            "brightness limit: %d of 255" % self.limit,
            "timeout:          %s"
            % ("%d s" % self.timeout if self.timeout else "off"),
        ]
        if self.ignored or self.last_ignored:
            count = ("%d or more" if self.ignored == 255 else "%d") % self.ignored
            lines.append(
                "ignored reports:  %s%s"
                % (count, " (the most recent report was one of them)"
                   if self.last_ignored else "")
            )
        if self.stack_total is None:
            lines.append("stack:            not reported by this firmware")
        else:
            lines.append(
                "stack:            %d/%d bytes%s"
                % (self.stack_used, self.stack_total,
                   " (LOW: nearly full, the firmware may crash)"
                   if self.stack_low else "")
            )
        lines.append("protocol:         %d" % self.protocol)
        if self.protocol != PROTOCOL_VERSION:
            lines.append(
                "note:             this tool speaks protocol %d; what it "
                "shows here may be wrong" % PROTOCOL_VERSION
            )
        return lines


class Lamp:
    def __init__(self, transport):
        self.transport = transport

    def close(self):
        self.transport.close()

    def write(self, light):
        self.transport.write_output(light.report())

    def status(self):
        return Status(
            self.transport.get_feature(REPORT_ID_FEATURE, FEATURE_REPORT_SIZE)
        )

    def _settings(self, limit, timeout):
        current = self.status()
        if limit is None:
            limit = current.limit
        if timeout is None:
            timeout = current.timeout
        if not 0 <= limit <= 255:
            raise LampError("the brightness limit must be 0..255")
        if not 0 <= timeout <= 65535:
            raise LampError("the timeout must be 0..65535 seconds")
        report = bytearray(FEATURE_REPORT_SIZE)
        report[FEAT_ID] = REPORT_ID_FEATURE
        report[FEAT_LIMIT] = limit
        report[FEAT_TIMEOUT_L] = timeout & 0xFF
        report[FEAT_TIMEOUT_H] = timeout >> 8
        return report

    def configure(self, limit=None, timeout=None):
        """Change the brightness limit and/or the timeout, keeping the
        other one."""
        self.transport.set_feature(self._settings(limit, timeout))

    def enter_bootloader(self):
        report = self._settings(None, None)
        report[FEAT_COMMAND_A], report[FEAT_COMMAND_B] = BOOTLOADER_MAGIC
        self.transport.set_feature(report)


# --------------------------------------------------------------------------
# run: ask a check command what to show, write it, repeat


def run_check(command, timeout):
    """Run the check command. Return the Light it asked for, or None."""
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
        return parse_light(lines[0])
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
        limit=None,
        timeout=None,
        device=None,
        opener=open_lamp,
        sleep=time.sleep,
    ):
        self.check = check
        self.interval = interval
        self.check_timeout = check_timeout
        self.limit = limit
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
        lamp = None
        try:
            lamp = self.opener(self.device)
            if self.limit is not None or self.timeout is not None:
                # the settings are volatile: apply them on every (re)connect
                lamp.configure(self.limit, self.timeout)
        except (LampError, OSError) as error:
            if lamp is not None:
                # opened but not usable: do not leave the descriptor behind,
                # this is retried every round for as long as we run
                try:
                    lamp.close()
                except OSError:
                    pass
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
        """One round: check, then write. Returns the Light written, or
        None."""
        light = run_check(self.check, self.check_timeout)
        if light is None or not self._connect():
            return None
        try:
            # Written every round even when unchanged: the write is what
            # tells the lamp that the host is alive.
            self.lamp.write(light)
        except OSError as error:
            self._disconnect(error)
            return None
        if light != self.last:
            log("showing %s" % light.describe())
            self.last = light
        return light

    def loop(self, exit_light=None):
        while not self.stopping:
            self.step()
            waited = 0.0
            while not self.stopping and waited < self.interval:
                pause = min(1.0, self.interval - waited)
                self.sleep(pause)
                waited += pause
        if exit_light is not None and self._connect():
            try:
                self.lamp.write(exit_light)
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

    sub.add_parser("list", help="list the lamps that are plugged in")

    p = sub.add_parser(
        "set",
        help="show something",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        description="WHAT is one of:\n"
        "  a preset           %s\n"
        "  ansi COLOUR        one of 16 ANSI colours, 0..15 or a name "
        "(usb-status-lamp colors)\n"
        "  rgb RRGGBB         any colour, as hex or as R,G,B\n\n"
        "examples:\n"
        "  usb-status-lamp set ok\n"
        "  usb-status-lamp set ansi 2 --pattern breathe --brightness high\n"
        "  usb-status-lamp set rgb FF8000 --pattern double\n"
        "  usb-status-lamp set error blink\n"
        % " ".join(PRESETS),
    )
    _light_arguments(p)

    sub.add_parser("off", help="same as: set off")
    sub.add_parser("presets", help="list the presets (ok, error, ...)")
    sub.add_parser("colors", help="list the ANSI colours")
    sub.add_parser("status", help="read back what the lamp is doing")

    p = sub.add_parser(
        "limit",
        help="set the brightness limit: what 100 %% brightness means "
        "(volatile; default 128)",
    )
    p.add_argument("value", type=int, metavar="0..255")

    p = sub.add_parser(
        "timeout",
        help="seconds without a report before the lamp shows 'unknown' "
        "(0 = never; volatile)",
    )
    p.add_argument("seconds", type=int, metavar="SECONDS")

    sub.add_parser(
        "bootloader", help="restart the lamp into its USB bootloader"
    )

    p = sub.add_parser(
        "run",
        help="run a check command again and again and show what it asks for",
        description="CHECK is run every INTERVAL seconds. It prints one "
        "line, written like the arguments of `set` (for example 'ok', "
        "'error blink' or 'rgb FF8000 --pattern double'), and exits with "
        "0. Anything else writes nothing, and the lamp shows 'unknown' "
        "once its timeout is over.",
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
    p.add_argument("--limit", type=int, metavar="0..255",
                   help="brightness limit to set whenever the lamp appears")
    p.add_argument("--timeout", type=int, metavar="SECONDS",
                   help="timeout to set whenever the lamp appears")
    p.add_argument(
        "--exit-state",
        metavar="WHAT",
        help="what to leave behind on SIGTERM/SIGINT, written like the "
        "arguments of `set` (default: leave the last one; the lamp then "
        "shows 'unknown' after its timeout)",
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

    if args.command == "presets":
        for name, (color, pattern, brightness, meaning) in PRESETS.items():
            print("%-12s ansi %-7s %-8s %-9s report %s   %s" % (
                name, color, pattern, brightness,
                " ".join("%02x" % byte for byte in preset_light(name).report()),
                meaning))
        return 0

    if args.command == "colors":
        for number, name in enumerate(ANSI_COLORS):
            print("%2d  %s" % (number, name))
        return 0

    if args.command == "run":
        return command_run(args)

    light = None
    if args.command == "set":
        light = make_light(args.words, args.pattern, args.brightness)
    elif args.command == "off":
        light = preset_light("off")

    lamp = open_lamp(args.device)
    try:
        if light is not None:
            lamp.write(light)
        elif args.command == "status":
            print("\n".join(lamp.status().lines()))
        elif args.command == "limit":
            lamp.configure(limit=args.value)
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
    if args.limit is not None and not 0 <= args.limit <= 255:
        raise LampError("--limit must be 0..255")
    if args.timeout is not None and not 0 <= args.timeout <= 65535:
        raise LampError("--timeout must be 0..65535")
    exit_light = (
        parse_light(args.exit_state) if args.exit_state is not None else None
    )
    runner = Runner(
        check,
        interval=args.interval,
        check_timeout=args.check_timeout,
        limit=args.limit,
        timeout=args.timeout,
        device=args.device,
    )
    signal.signal(signal.SIGTERM, runner.stop)
    signal.signal(signal.SIGINT, runner.stop)
    runner.loop(exit_light)
    return 0


if __name__ == "__main__":
    sys.exit(main())
