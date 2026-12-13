# SPDX-License-Identifier: MIT
"""Tests for host/usb_status_lamp.py. No hardware needed.

    python3 -m unittest discover -s host/tests -v
"""

import io
import os
import re
import stat
import sys
import tempfile
import unittest
from contextlib import redirect_stderr, redirect_stdout

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, os.path.dirname(HERE))

import usb_status_lamp as usl  # noqa: E402


class FakeLampDevice:
    """A model of the firmware's side of the protocol (docs/protocol.md)."""

    # what the firmware's palette says for a few colours (config.h)
    PALETTE = {0: (0, 0, 0), 1: (255, 0, 0), 2: (0, 255, 0), 4: (0, 0, 255)}

    def __init__(self):
        self.protocol = usl.PROTOCOL_VERSION
        self.mode = 0
        self.last = 0
        self.rgb = (0, 0, 0)
        self.flags = usl.FLAG_BOOT
        self.ignored = 0
        self.limit = 128
        self.timeout = 60
        self.stack = (42, 138)
        self.writes = []
        self.bootloader = False
        self.unplugged = False
        self.closed = False

    # transport interface
    def write_output(self, report):
        if self.unplugged:
            raise OSError(19, "No such device")
        report = bytes(report)
        self.writes.append(report)
        if report[0] == usl.REPORT_ID_ANSI and len(report) >= usl.ANSI_REPORT_SIZE:
            self.mode, self.last = report[0], report[1]
            self.rgb = self.PALETTE.get(report[1] & 0x0F, (9, 9, 9))
            self.flags = 0
        elif report[0] == usl.REPORT_ID_RGB and len(report) >= usl.RGB_REPORT_SIZE:
            self.mode, self.last = report[0], report[1] & 0xF0
            self.rgb = tuple(report[2:5])
            self.flags = 0
        else:
            self.ignored = min(255, self.ignored + 1)
            self.flags |= usl.FLAG_IGNORED

    def get_feature(self, report_id, length):
        if self.unplugged:
            raise OSError(19, "No such device")
        if report_id != usl.REPORT_ID_FEATURE:
            raise OSError(32, "Broken pipe")  # the device answers STALL
        report = bytes(
            [
                usl.REPORT_ID_FEATURE,
                self.protocol,
                self.flags,
                self.ignored,
                self.mode,
                self.last,
                self.rgb[0],
                self.rgb[1],
                self.rgb[2],
                self.limit,
                self.timeout & 0xFF,
                self.timeout >> 8,
                0,
                0,
                self.stack[0],
                self.stack[1],
            ]
        )
        return report[:length]

    def set_feature(self, report):
        if self.unplugged:
            raise OSError(19, "No such device")
        assert usl.FEATURE_REPORT_MIN <= len(report) <= usl.FEATURE_REPORT_SIZE
        assert report[usl.FEAT_ID] == usl.REPORT_ID_FEATURE
        self.limit = report[usl.FEAT_LIMIT]
        self.timeout = report[usl.FEAT_TIMEOUT_L] | (report[usl.FEAT_TIMEOUT_H] << 8)
        if (report[usl.FEAT_COMMAND_A], report[usl.FEAT_COMMAND_B]) == usl.BOOTLOADER_MAGIC:
            self.bootloader = True

    def close(self):
        self.closed = True


def quiet(function, *args, **kwargs):
    """Call function, returning (result, stdout, stderr)."""
    out, err = io.StringIO(), io.StringIO()
    with redirect_stdout(out), redirect_stderr(err):
        result = function(*args, **kwargs)
    return result, out.getvalue(), err.getvalue()


def report(text):
    """The Output report for a `set` line, as hex."""
    return usl.parse_light(text).report().hex()


class ReportBytesTest(unittest.TestCase):
    """The bytes on the wire, against the examples in the protocol."""

    def test_ansi_example(self):
        # 0x32 = steady, max brightness, green (ANSI 2)
        light = usl.Light(color=2, pattern=0, brightness=3)
        self.assertEqual(light.report(), bytes([0x01, 0x32]))

    def test_rgb_example(self):
        # 30 FF 80 00 = steady, max brightness, orange
        light = usl.Light(rgb=(0xFF, 0x80, 0x00), pattern=0, brightness=3)
        self.assertEqual(light.report(), bytes([0x02, 0x30, 0xFF, 0x80, 0x00]))

    def test_every_ansi_byte(self):
        seen = set()
        for pattern in range(4):
            for brightness in range(4):
                for color in range(16):
                    data = usl.Light(color=color, pattern=pattern,
                                     brightness=brightness).report()
                    self.assertEqual(len(data), usl.ANSI_REPORT_SIZE)
                    self.assertEqual(data[0], usl.REPORT_ID_ANSI)
                    self.assertEqual(data[1] >> 6, pattern)
                    self.assertEqual((data[1] >> 4) & 3, brightness)
                    self.assertEqual(data[1] & 0x0F, color)
                    seen.add(data[1])
        self.assertEqual(len(seen), 256)

    def test_rgb_control_byte(self):
        for pattern in range(4):
            for brightness in range(4):
                data = usl.Light(rgb=(1, 2, 3), pattern=pattern,
                                 brightness=brightness).report()
                self.assertEqual(len(data), usl.RGB_REPORT_SIZE)
                self.assertEqual(data[0], usl.REPORT_ID_RGB)
                self.assertEqual(data[1], (pattern << 6) | (brightness << 4))
                self.assertEqual(data[1] & 0x0F, 0)  # reserved bits are 0
                self.assertEqual(data[2:], bytes([1, 2, 3]))

    def test_field_order(self):
        self.assertEqual(usl.PATTERNS, ("solid", "blink", "double", "breathe"))
        self.assertEqual(usl.BRIGHTNESS, ("standard", "low", "high", "max"))
        self.assertEqual(usl.BRIGHTNESS_PERCENT, (25, 10, 50, 100))

    def test_light_needs_exactly_one_colour(self):
        with self.assertRaises(ValueError):
            usl.Light()
        with self.assertRaises(ValueError):
            usl.Light(color=1, rgb=(1, 2, 3))


class SetTextTest(unittest.TestCase):
    def test_the_documented_examples(self):
        self.assertEqual(report("ok"), "0102")
        self.assertEqual(report("ansi 2 --pattern breathe --brightness high"), "01e2")
        self.assertEqual(report("rgb FF8000 --pattern double"), "0280ff8000")

    def test_presets(self):
        # the former pattern table, as ANSI colours and the four patterns
        self.assertEqual(report("off"), "0100")
        self.assertEqual(report("ok"), "0102")            # green, steady
        self.assertEqual(report("maintenance"), "0104")   # blue, steady
        self.assertEqual(report("warning"), "0103")       # yellow, steady
        self.assertEqual(report("error"), "0101")         # red, steady
        self.assertEqual(report("critical"), "01b1")      # red, double flash, max
        self.assertEqual(report("attention"), "0143")     # yellow, slow blink
        self.assertEqual(report("busy"), "01c4")          # blue, breathing
        self.assertEqual(report("standby"), "01c2")       # green, breathing
        self.assertEqual(len(usl.PRESETS), 9)
        for name in usl.PRESETS:
            self.assertEqual(usl.preset_light(name).preset(), name)
        # no two presets are the same light
        lights = [usl.preset_light(name).report() for name in usl.PRESETS]
        self.assertEqual(len(set(lights)), len(lights))

    def test_preset_with_overrides(self):
        self.assertEqual(report("ok --brightness low"), "0112")
        self.assertEqual(report("error blink"), "0141")
        self.assertEqual(report("critical --pattern solid --brightness standard"), "0101")
        self.assertEqual(report(" OK \n"), "0102")

    def test_ansi_by_number_and_name(self):
        for number, name in enumerate(usl.ANSI_COLORS):
            expected = "01%02x" % number
            self.assertEqual(report("ansi %d" % number), expected)
            self.assertEqual(report("ansi 0x%x" % number), expected)
            self.assertEqual(report("ansi %s" % name), expected)
            self.assertEqual(report(name), expected)  # "ansi" may be left out
        self.assertEqual(report("ansi bright_red"), "0109")
        self.assertEqual(report("ansi 'Bright Red'"), "0109")
        self.assertEqual(report("ansi gray"), "0108")
        self.assertEqual(report("ansi off"), "0100")

    def test_ansi_boundaries(self):
        self.assertEqual(report("ansi 0"), "0100")
        self.assertEqual(report("ansi 15"), "010f")
        self.assertEqual(report("ansi 15 -p 3 -b 3"), "01ff")
        for text in ["ansi 16", "ansi -1", "ansi", "ansi 1 2", "ansi mauve",
                     "ansi 1.5"]:
            with self.assertRaises(usl.LampError, msg=text):
                usl.parse_light(text)

    def test_patterns_and_brightness(self):
        for value, name in enumerate(usl.PATTERNS):
            expected = "01%02x" % ((value << 6) | 1)
            self.assertEqual(report("ansi 1 --pattern %s" % name), expected)
            self.assertEqual(report("ansi 1 -p %d" % value), expected)
            self.assertEqual(report("ansi 1 %s" % name), expected)
            self.assertEqual(report("ansi 1 --pattern=%s" % name.upper()), expected)
        for value, name in enumerate(usl.BRIGHTNESS):
            expected = "01%02x" % ((value << 4) | 1)
            self.assertEqual(report("ansi 1 --brightness %s" % name), expected)
            self.assertEqual(report("ansi 1 -b %d" % value), expected)
            self.assertEqual(report("ansi 1 %s" % name), expected)
        self.assertEqual(report("ansi 1 breathe high"), "01e1")
        self.assertEqual(report("ansi 1 high breathe"), "01e1")
        for text in ["ansi 1 --pattern 4", "ansi 1 --pattern sparkle",
                     "ansi 1 --brightness 4", "ansi 1 --brightness dim",
                     "ansi 1 --pattern -1", "ansi 1 blink double",
                     "ansi 1 low high", "ansi 1 blink --pattern solid",
                     "ok --colour red"]:
            with self.assertRaises(usl.LampError, msg=text):
                usl.parse_light(text)

    def test_rgb(self):
        self.assertEqual(report("rgb FF8000"), "0200ff8000")
        self.assertEqual(report("rgb ff8000"), "0200ff8000")
        self.assertEqual(report("rgb '#ff8000'"), "0200ff8000")
        self.assertEqual(report("rgb 255,128,0"), "0200ff8000")
        self.assertEqual(report("rgb 255 128 0"), "0200ff8000")
        self.assertEqual(report("rgb 0xff 0x80 0"), "0200ff8000")
        self.assertEqual(report("rgb 000000"), "0200000000")
        self.assertEqual(report("rgb FFFFFF -p breathe -b max"), "02f0ffffff")
        self.assertEqual(report("rgb 000001 double low"), "0290000001")
        self.assertEqual(report("rgb 255 128 0 blink"), "0240ff8000")

    def test_rgb_rejects(self):
        for text in ["rgb", "rgb FF80", "rgb FF800000", "rgb GG8000",
                     "rgb 256,0,0", "rgb -1,0,0", "rgb 1,2", "rgb 1,2,3,4",
                     "rgb red"]:
            with self.assertRaises(usl.LampError, msg=text):
                usl.parse_light(text)

    def test_rejects(self):
        for text in ["", "   ", "mauve", "ok now", "ok error", "4", "0x32",
                     "ok 'unterminated"]:
            with self.assertRaises(usl.LampError, msg=text):
                usl.parse_light(text)

    def test_describe(self):
        self.assertEqual(usl.parse_light("ok").describe(),
                         "ok: ansi green (2), solid, standard")
        self.assertEqual(usl.parse_light("critical").describe(),
                         "critical: ansi red (1), double, max")
        self.assertEqual(usl.parse_light("ansi 9 blink low").describe(),
                         "ansi bright-red (9), blink, low")
        self.assertEqual(usl.parse_light("rgb FF8000 --pattern double").describe(),
                         "rgb ff8000, double, standard")

    def test_names_do_not_collide(self):
        words = (list(usl.PRESETS) + list(usl.ANSI_COLORS) + list(usl.PATTERNS)
                 + list(usl.BRIGHTNESS) + ["ansi", "rgb"])
        clash = set(usl.PRESETS) & (set(usl.ANSI_COLORS) | set(usl.ANSI_ALIASES))
        self.assertEqual(clash, {"off"})  # and it means the same thing
        self.assertEqual(report("off"), report("ansi off"))
        others = [w for w in words if w != "off"]
        self.assertEqual(len(set(others)), len(others))
        for word in list(usl.PATTERNS) + list(usl.BRIGHTNESS) + ["ansi", "rgb"]:
            self.assertNotIn(word, usl.PRESETS)
            self.assertNotIn(word, usl.ANSI_COLORS)


class FirmwareAgreementTest(unittest.TestCase):
    """The constants here and those in the firmware must not drift apart."""

    def read(self, name):
        path = os.path.join(REPO, "firmware", "src", name)
        if not os.path.exists(path):
            self.skipTest("firmware sources not found")
        with open(path) as handle:
            return handle.read()

    def defines(self, name):
        return {
            key: int(value, 0)
            for key, value in re.findall(
                r"^#define\s+(\w+)\s+(0x[0-9A-Fa-f]+|\d+)\b", self.read(name), re.M
            )
        }

    def test_reports(self):
        protocol = self.defines("protocol.h")
        for key in ["PROTOCOL_VERSION", "REPORT_ID_ANSI", "REPORT_ID_RGB",
                    "REPORT_ID_FEATURE", "ANSI_REPORT_SIZE", "RGB_REPORT_SIZE",
                    "FEATURE_REPORT_SIZE", "CTRL_PATTERN_SHIFT",
                    "CTRL_BRIGHTNESS_SHIFT", "FEAT_ID", "FEAT_PROTOCOL",
                    "FEAT_FLAGS", "FEAT_IGNORED", "FEAT_MODE", "FEAT_LAST",
                    "FEAT_R", "FEAT_G", "FEAT_B", "FEAT_LIMIT",
                    "FEAT_TIMEOUT_L", "FEAT_TIMEOUT_H", "FEAT_COMMAND_A",
                    "FEAT_COMMAND_B", "FEAT_STACK_USED", "FEAT_STACK_TOTAL",
                    "FEATURE_REPORT_MIN"]:
            self.assertEqual(protocol[key], getattr(usl, key), key)
        self.assertEqual(protocol["LAMP_FLAG_STALE"], usl.FLAG_STALE)
        self.assertEqual(protocol["LAMP_FLAG_BOOT"], usl.FLAG_BOOT)
        self.assertEqual(protocol["LAMP_FLAG_IGNORED"], usl.FLAG_IGNORED)
        self.assertEqual(protocol["LAMP_FLAG_STACK_LOW"], usl.FLAG_STACK_LOW)
        self.assertEqual(
            (protocol["BOOTLOADER_MAGIC_A"], protocol["BOOTLOADER_MAGIC_B"]),
            usl.BOOTLOADER_MAGIC,
        )

    def test_patterns_and_brightness(self):
        protocol = self.defines("protocol.h")
        for value, name in enumerate(usl.PATTERNS):
            self.assertEqual(protocol["PATTERN_" + name.upper()], value, name)
        for value, name in enumerate(usl.BRIGHTNESS):
            self.assertEqual(protocol["BRIGHTNESS_" + name.upper()], value, name)
        # the shares in config.h are (n + 1) / 256, in field order
        shares = re.search(r"#define\s+BRIGHTNESS_SHARES\s+\{([^}]*)\}",
                           self.read("config.h")).group(1)
        percent = [round((int(n) + 1) * 100 / 256) for n in shares.split(",")]
        self.assertEqual(tuple(percent), usl.BRIGHTNESS_PERCENT)

    def test_ansi_colour_names(self):
        rows = re.findall(r"^\s*COLOR\(\s*(\d+),\s*(\w+),", self.read("config.h"), re.M)
        self.assertEqual(len(rows), 16)
        for index, (number, name) in enumerate(rows):
            self.assertEqual(int(number), index)
            self.assertEqual(name.replace("_", "-"), usl.ANSI_COLORS[index])

    def test_presets_use_what_the_firmware_has(self):
        for name, (color, pattern, brightness, _) in usl.PRESETS.items():
            self.assertIn(color, usl.ANSI_COLORS, name)
            self.assertIn(pattern, usl.PATTERNS, name)
            self.assertIn(brightness, usl.BRIGHTNESS, name)

    def test_usb_identity(self):
        config = self.defines("config.h")
        self.assertEqual(config["USB_VID"], usl.USB_VID)
        self.assertEqual(config["USB_PID"], usl.USB_PID)
        name = re.search(
            r'#define\s+USB_STR_PRODUCT\s+"([^"]*)"', self.read("config.h")
        ).group(1)
        self.assertEqual(name, usl.PRODUCT_NAME)


class HidrawTest(unittest.TestCase):
    def test_ioctl_numbers(self):
        # values of HIDIOCSFEATURE(9) / HIDIOCGFEATURE(9) from <linux/hidraw.h>
        self.assertEqual(usl.HIDIOCSFEATURE(9), 0xC0094806)
        self.assertEqual(usl.HIDIOCGFEATURE(9), 0xC0094807)
        self.assertEqual(usl.HIDIOCGFEATURE(usl.FEATURE_REPORT_SIZE), 0xC0104807)

    def test_write_starts_with_the_report_id(self):
        with tempfile.TemporaryDirectory() as tmp:
            node = os.path.join(tmp, "hidraw0")
            open(node, "wb").close()
            transport = usl.HidrawTransport(node)
            usl.Lamp(transport).write(usl.parse_light("ok"))
            transport.close()
            with open(node, "rb") as handle:
                self.assertEqual(handle.read(), bytes([0x01, 0x02]))
            transport = usl.HidrawTransport(node)
            usl.Lamp(transport).write(usl.parse_light("rgb FF8000 -b max"))
            transport.close()
            with open(node, "rb") as handle:
                self.assertEqual(handle.read(), bytes([0x02, 0x30, 0xFF, 0x80, 0x00]))

    def test_open_errors_are_readable(self):
        with self.assertRaises(usl.LampError) as caught:
            usl.HidrawTransport("/nonexistent/hidraw9")
        self.assertIn("/nonexistent/hidraw9", str(caught.exception))

    @unittest.skipIf(os.geteuid() == 0, "root can open anything")
    def test_permission_hint(self):
        with tempfile.TemporaryDirectory() as tmp:
            node = os.path.join(tmp, "hidraw0")
            open(node, "wb").close()
            os.chmod(node, 0)
            with self.assertRaises(usl.LampError) as caught:
                usl.HidrawTransport(node)
            self.assertIn("udev", str(caught.exception))


class FindDevicesTest(unittest.TestCase):
    def make(self, root, name, hid_id, hid_name):
        device = os.path.join(root, "class", "hidraw", name, "device")
        os.makedirs(device)
        with open(os.path.join(device, "uevent"), "w") as handle:
            handle.write("DRIVER=hid-generic\n")
            handle.write("HID_ID=%s\n" % hid_id)
            handle.write("HID_NAME=%s\n" % hid_name)
            handle.write("HID_PHYS=usb-0000:00:14.0-3/input0\n")

    def test_matches_id_and_name(self):
        with tempfile.TemporaryDirectory() as root:
            self.make(root, "hidraw0", "0003:0000046D:0000C52B", "Logitech USB Receiver")
            self.make(root, "hidraw3", "0003:00001209:00000001", "usb-status-lamp USB Status Lamp")
            # someone else's prototype on the shared test PID
            self.make(root, "hidraw4", "0003:00001209:00000001", "ACME Thing")
            self.make(root, "hidraw5", "0003:00001209:00000002", "x USB Status Lamp")
            self.make(root, "hidraw7", "0003:00001209:00000001", "usb-status-lamp USB Status Lamp")
            os.makedirs(os.path.join(root, "class", "hidraw", "hidraw9"))  # no uevent
            self.assertEqual(
                usl.find_devices(root, "/dev"), ["/dev/hidraw3", "/dev/hidraw7"]
            )

    def test_none(self):
        with tempfile.TemporaryDirectory() as root:
            self.assertEqual(usl.find_devices(root, "/dev"), [])


class ChooseDeviceTest(unittest.TestCase):
    def setUp(self):
        self.saved = os.environ.pop("USB_STATUS_LAMP_DEVICE", None)
        self.addCleanup(self.restore)

    def restore(self):
        os.environ.pop("USB_STATUS_LAMP_DEVICE", None)
        if self.saved is not None:
            os.environ["USB_STATUS_LAMP_DEVICE"] = self.saved

    def test_the_only_lamp_is_used(self):
        self.assertEqual(usl.choose_device(None, ["/dev/hidraw3"]), "/dev/hidraw3")

    def test_no_lamp(self):
        with self.assertRaises(usl.LampError) as caught:
            usl.choose_device(None, [])
        self.assertIn("no USB status lamp", str(caught.exception))

    def test_several_lamps_need_a_choice(self):
        # never silently the first one
        with self.assertRaises(usl.LampError) as caught:
            usl.choose_device(None, ["/dev/hidraw3", "/dev/hidraw7"])
        message = str(caught.exception)
        self.assertIn("2 USB status lamps", message)
        self.assertIn("/dev/hidraw3", message)
        self.assertIn("/dev/hidraw7", message)
        self.assertIn("-d", message)

    def test_an_explicit_choice_wins(self):
        both = ["/dev/hidraw3", "/dev/hidraw7"]
        self.assertEqual(usl.choose_device("/dev/hidraw7", both), "/dev/hidraw7")
        os.environ["USB_STATUS_LAMP_DEVICE"] = "/dev/hidraw3"
        self.assertEqual(usl.choose_device(None, both), "/dev/hidraw3")
        # the option beats the environment
        self.assertEqual(usl.choose_device("/dev/hidraw7", both), "/dev/hidraw7")


class LampTest(unittest.TestCase):
    def setUp(self):
        self.device = FakeLampDevice()
        self.lamp = usl.Lamp(self.device)

    def status_text(self):
        return "\n".join(self.lamp.status().lines())

    def test_status_after_power_up(self):
        status = self.lamp.status()
        self.assertTrue(status.waiting)
        self.assertFalse(status.stale)
        self.assertIsNone(status.written)
        self.assertEqual((status.limit, status.timeout), (128, 60))
        text = self.status_text()
        self.assertIn('showing:          the lamp\'s own "boot" display', text)
        self.assertIn("last write:       nothing yet", text)
        self.assertIn("brightness limit: 128 of 255", text)
        self.assertIn("timeout:          60 s", text)
        self.assertIn("stack:            42/138 bytes\n", text)
        self.assertIn("protocol:         3", text)
        self.assertNotIn("ignored", text)
        self.assertNotIn("note:", text)
        self.assertNotIn("LOW", text)

    def test_status_shows_the_stack(self):
        self.device.stack = (57, 138)
        status = self.lamp.status()
        self.assertEqual((status.stack_used, status.stack_total), (57, 138))
        self.assertFalse(status.stack_low)
        self.assertIn("stack:            57/138 bytes\n", self.status_text())
        # the firmware raises a flag when little is left; the tool shows it
        self.device.stack = (130, 138)
        self.device.flags |= usl.FLAG_STACK_LOW
        self.assertTrue(self.lamp.status().stack_low)
        self.assertIn("stack:            130/138 bytes (LOW", self.status_text())
        # the other flags still read as before
        self.assertTrue(self.lamp.status().waiting)
        self.device.stack = (0, 255)
        self.device.flags = 0
        self.assertIn("stack:            0/255 bytes\n", self.status_text())

    def test_status_with_firmware_from_before_the_stack_figures(self):
        # 14 bytes: everything else reads as usual, the stack is "not reported"
        full = self.device.get_feature
        self.device.get_feature = (
            lambda report_id, length: full(report_id, length)[:usl.FEATURE_REPORT_MIN])
        self.lamp.write(usl.parse_light("ok"))
        status = self.lamp.status()
        self.assertIsNone(status.stack_used)
        self.assertIsNone(status.stack_total)
        text = self.status_text()
        self.assertIn("stack:            not reported by this firmware", text)
        self.assertIn("last write:       ok:", text)
        self.assertIn("brightness limit: 128 of 255", text)
        # and the settings can still be changed
        self.lamp.configure(limit=50)
        self.assertEqual(self.device.limit, 50)

    def test_status_after_an_ansi_write(self):
        self.lamp.write(usl.parse_light("critical"))
        status = self.lamp.status()
        self.assertEqual(status.written, usl.parse_light("critical"))
        text = self.status_text()
        self.assertIn("showing:          what was last written", text)
        self.assertIn("last write:       critical: ansi red (1), double, max "
                      "-> LED colour ff0000", text)

    def test_status_after_an_rgb_write(self):
        self.lamp.write(usl.parse_light("rgb FF8000 --pattern double"))
        status = self.lamp.status()
        self.assertEqual(status.written.rgb, (255, 128, 0))
        self.assertIn("last write:       rgb ff8000, double, standard\n",
                      self.status_text())

    def test_status_says_unknown(self):
        self.lamp.write(usl.parse_light("ok"))
        self.device.flags = usl.FLAG_STALE
        text = self.status_text()
        self.assertIn('showing:          the lamp\'s own "unknown" display: '
                      "no report for 60 s", text)
        # what the host last said is still there to read
        self.assertIn("last write:       ok: ansi green (2), solid, standard", text)

    def test_unknown_display_and_a_host_that_writes_the_same_look(self):
        # purple blinking written by the host is not "unknown": the flags say so
        self.lamp.write(usl.parse_light("ansi magenta blink"))
        status = self.lamp.status()
        self.assertFalse(status.stale)
        self.assertIn("what was last written", self.status_text())

    def test_status_reports_ignored_writes(self):
        self.lamp.write(usl.parse_light("ok"))
        self.device.write_output(bytes([0x09, 0x00]))       # unknown Report ID
        self.device.write_output(bytes([0x02, 0x30, 0xFF]))  # too short
        status = self.lamp.status()
        self.assertEqual(status.ignored, 2)
        self.assertTrue(status.last_ignored)
        text = self.status_text()
        self.assertIn("ignored reports:  2 (the most recent report was one of them)", text)
        self.assertIn("last write:       ok:", text)  # unchanged
        self.lamp.write(usl.parse_light("ok"))
        text = self.status_text()
        self.assertIn("ignored reports:  2\n", text)
        self.device.ignored = 255
        self.assertIn("ignored reports:  255 or more", self.status_text())

    def test_status_warns_about_another_protocol(self):
        self.device.protocol = 4
        text = self.status_text()
        self.assertIn("protocol:         4", text)
        self.assertIn("note:             this tool speaks protocol 3", text)

    def test_status_with_older_firmware(self):
        # a lamp without Report IDs answers with something else entirely
        self.device.get_feature = lambda report_id, length: bytes(9)
        with self.assertRaises(usl.LampError) as caught:
            self.lamp.status()
        self.assertIn("older", str(caught.exception))
        self.device.get_feature = lambda report_id, length: bytes([3] * 13)
        with self.assertRaises(usl.LampError):
            self.lamp.status()

    def test_configure_keeps_the_other_setting(self):
        self.lamp.configure(limit=40)
        self.assertEqual((self.device.limit, self.device.timeout), (40, 60))
        self.lamp.configure(timeout=300)
        self.assertEqual((self.device.limit, self.device.timeout), (40, 300))
        self.lamp.configure(timeout=0)
        self.assertEqual(self.device.timeout, 0)
        self.assertIn("timeout:          off", self.status_text())
        self.lamp.configure(limit=0, timeout=65535)
        self.assertEqual((self.device.limit, self.device.timeout), (0, 65535))
        self.lamp.configure(limit=255)
        self.assertEqual(self.device.limit, 255)
        self.assertFalse(self.device.bootloader)

    def test_configure_range(self):
        for kwargs in [{"limit": 256}, {"limit": -1},
                       {"timeout": 65536}, {"timeout": -1}]:
            with self.assertRaises(usl.LampError):
                self.lamp.configure(**kwargs)
        self.assertEqual((self.device.limit, self.device.timeout), (128, 60))

    def test_bootloader(self):
        self.lamp.configure(limit=7)
        self.assertFalse(self.device.bootloader)
        self.lamp.enter_bootloader()
        self.assertTrue(self.device.bootloader)
        self.assertEqual(self.device.limit, 7)


class RunnerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.device = FakeLampDevice()
        self.opens = 0
        self.present = True

    def opener(self, device=None):
        self.opens += 1
        if not self.present:
            raise usl.LampError("no USB status lamp found")
        return usl.Lamp(self.device)

    def script(self, body):
        path = os.path.join(self.tmp.name, "check%d.sh" % len(os.listdir(self.tmp.name)))
        with open(path, "w") as handle:
            handle.write("#!/bin/sh\n" + body + "\n")
        os.chmod(path, os.stat(path).st_mode | stat.S_IXUSR)
        return [path]

    def runner(self, body, **kwargs):
        kwargs.setdefault("opener", self.opener)
        kwargs.setdefault("sleep", lambda seconds: None)
        return usl.Runner(self.script(body), **kwargs)

    def written(self):
        return [data.hex() for data in self.device.writes]

    def test_writes_what_the_check_prints(self):
        runner = self.runner("echo critical")
        light, _, err = quiet(runner.step)
        self.assertEqual(light, usl.parse_light("critical"))
        self.assertEqual(self.written(), ["01b1"])
        self.assertIn("critical: ansi red (1), double, max", err)

    def test_check_may_use_everything_set_understands(self):
        for body, expected in [
            ("echo ok", "0102"),
            ("echo error blink", "0141"),
            ("echo ansi 2 --pattern breathe --brightness high", "01e2"),
            ("echo ansi bright-yellow", "010b"),
            ("echo rgb FF8000 --pattern double", "0280ff8000"),
            ("echo rgb 255,128,0 breathe max", "02f0ff8000"),
        ]:
            self.device.writes.clear()
            quiet(self.runner(body).step)
            self.assertEqual(self.written(), [expected], body)

    def test_rewrites_every_round(self):
        # the repeated write is the heartbeat that keeps the lamp from
        # declaring the host unknown
        runner = self.runner("echo ok")
        for _ in range(5):
            quiet(runner.step)
        self.assertEqual(self.written(), ["0102"] * 5)
        self.assertEqual(self.opens, 1)

    def test_reports_a_change_once(self):
        runner = self.runner("echo ok")
        _, _, first = quiet(runner.step)
        _, _, second = quiet(runner.step)
        self.assertIn("showing ok", first)
        self.assertEqual(second, "")

    def test_only_first_line_counts(self):
        runner = self.runner("echo warning; echo 'details for the log'")
        quiet(runner.step)
        self.assertEqual(self.written(), ["0103"])

    def test_failed_check_writes_nothing(self):
        for body in ["exit 1", "echo ok; exit 3", "echo", "echo mauve",
                     "echo ansi 16", "echo rgb FF80", "echo ok --pattern 9",
                     "echo oops >&2; exit 2"]:
            self.device.writes.clear()
            runner = self.runner(body)
            light, _, err = quiet(runner.step)
            self.assertIsNone(light, body)
            self.assertEqual(self.device.writes, [], body)
            self.assertTrue(err, body)

    def test_missing_check_command(self):
        runner = usl.Runner(["/nonexistent/check"], opener=self.opener,
                            sleep=lambda seconds: None)
        light, _, err = quiet(runner.step)
        self.assertIsNone(light)
        self.assertIn("failed to start", err)

    def test_hung_check_times_out(self):
        runner = self.runner("sleep 30; echo ok", check_timeout=0.3)
        light, _, err = quiet(runner.step)
        self.assertIsNone(light)
        self.assertIn("timed out", err)
        self.assertEqual(self.device.writes, [])

    def test_waits_for_the_lamp(self):
        self.present = False
        runner = self.runner("echo ok")
        _, _, err1 = quiet(runner.step)
        _, _, err2 = quiet(runner.step)
        self.assertIn("keep trying", err1)
        self.assertEqual(err2, "")  # said once, not every round
        self.present = True
        light, _, err3 = quiet(runner.step)
        self.assertEqual(light, usl.parse_light("ok"))
        self.assertIn("lamp found", err3)

    def test_reconnects_after_unplug(self):
        runner = self.runner("echo ok", limit=50, timeout=120)
        quiet(runner.step)
        self.assertEqual((self.device.limit, self.device.timeout), (50, 120))
        self.device.unplugged = True
        light, _, err = quiet(runner.step)
        self.assertIsNone(light)
        self.assertIn("lost the lamp", err)
        self.assertTrue(self.device.closed)
        # plugged back in: power-up defaults, which must be applied again
        self.device.unplugged = False
        self.device.limit, self.device.timeout = 128, 60
        light, _, _ = quiet(runner.step)
        self.assertEqual(light, usl.parse_light("ok"))
        self.assertEqual((self.device.limit, self.device.timeout), (50, 120))
        self.assertEqual(self.opens, 2)

    def test_a_lamp_that_opens_but_cannot_be_set_up_is_closed(self):
        # configure() fails after the open succeeded
        def broken(report):
            raise OSError(5, "Input/output error")

        self.device.set_feature = broken
        runner = self.runner("echo ok", limit=50)
        for _ in range(5):
            light, _, _ = quiet(runner.step)
            self.assertIsNone(light)
            self.assertTrue(self.device.closed)
            self.device.closed = False
        self.assertEqual(self.opens, 5)
        self.assertIsNone(runner.lamp)
        self.assertEqual(self.device.writes, [])
        # once it works again, the runner carries on
        del self.device.set_feature
        light, _, err = quiet(runner.step)
        self.assertEqual(light, usl.parse_light("ok"))
        self.assertEqual(self.device.limit, 50)
        self.assertIn("lamp found", err)

    def test_failed_setup_does_not_leak_file_descriptors(self):
        # the real transport on a plain file: open works, the HID ioctl of
        # configure() does not
        node = os.path.join(self.tmp.name, "hidraw0")
        open(node, "wb").close()

        def count():
            return len(os.listdir("/proc/self/fd"))

        runner = usl.Runner(self.script("echo ok"), limit=50, device=node,
                            sleep=lambda seconds: None)
        quiet(runner.step)
        before = count()
        for _ in range(20):
            light, _, _ = quiet(runner.step)
            self.assertIsNone(light)
        self.assertEqual(count(), before)

    def test_loop_stops_and_leaves_exit_state(self):
        sleeps = []
        runner = self.runner("echo ok", interval=20)

        def sleep(seconds):
            sleeps.append(seconds)
            if len(sleeps) == 45:
                runner.stop()

        runner.sleep = sleep
        quiet(runner.loop, usl.parse_light("off"))
        # 20 s between checks, in 1 s steps so that a signal is noticed
        self.assertEqual(self.written(), ["0102", "0102", "0102", "0100"])
        self.assertTrue(all(seconds <= 1.0 for seconds in sleeps))

    def test_loop_without_exit_state_leaves_the_last_one(self):
        runner = self.runner("echo error")
        runner.sleep = lambda seconds: runner.stop()
        quiet(runner.loop)
        self.assertEqual(self.written(), ["0101"])


class CommandLineTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.node = os.path.join(self.tmp.name, "hidraw0")
        open(self.node, "wb").close()

    def written(self):
        with open(self.node, "rb") as handle:
            return handle.read().hex()

    def run_set(self, *words):
        # each run opens the stand-in file afresh and writes at its start,
        # so start from an empty file
        open(self.node, "wb").close()
        return quiet(usl.main, ["-d", self.node, "set"] + list(words))

    def test_the_documented_commands(self):
        code, _, err = self.run_set("ok")
        self.assertEqual((code, err), (0, ""))
        self.assertEqual(self.written(), "0102")
        self.run_set("ansi", "2", "--pattern", "breathe", "--brightness", "high")
        self.assertEqual(self.written(), "01e2")
        self.run_set("rgb", "FF8000", "--pattern", "double")
        self.assertEqual(self.written(), "0280ff8000")

    def test_set_variants(self):
        for words, expected in [
            (["error"], "0101"),
            (["error", "blink"], "0141"),
            (["critical"], "01b1"),
            (["ansi", "bright-red", "-b", "low"], "0119"),
            (["green"], "0102"),
            (["rgb", "255,128,0", "-b", "max"], "0230ff8000"),
            (["rgb", "255", "128", "0"], "0200ff8000"),
            (["-p", "breathe", "ok"], "01c2"),
        ]:
            code, _, _ = self.run_set(*words)
            self.assertEqual(code, 0, words)
            self.assertEqual(self.written(), expected, words)

    def test_off(self):
        self.run_set("busy")
        self.assertEqual(self.written(), "01c4")
        quiet(usl.main, ["-d", self.node, "off"])
        self.assertEqual(self.written(), "0100")

    def test_presets_and_colors(self):
        code, out, _ = quiet(usl.main, ["presets"])
        self.assertEqual(code, 0)
        lines = out.strip().splitlines()
        self.assertEqual(len(lines), len(usl.PRESETS))
        self.assertRegex(lines[1], r"^ok\s+ansi green\s+solid\s+standard\s+report 01 02\s")
        self.assertRegex(out, r"(?m)^critical\s+ansi red\s+double\s+max\s+report 01 b1\s")
        code, out, _ = quiet(usl.main, ["colors"])
        self.assertEqual(code, 0)
        lines = out.splitlines()
        self.assertEqual(len(lines), 16)
        self.assertEqual(lines[2].split(), ["2", "green"])
        self.assertEqual(lines[15].split(), ["15", "bright-white"])

    def test_device_from_environment(self):
        os.environ["USB_STATUS_LAMP_DEVICE"] = self.node
        self.addCleanup(os.environ.pop, "USB_STATUS_LAMP_DEVICE")
        code, _, _ = quiet(usl.main, ["set", "ok"])
        self.assertEqual(code, 0)
        self.assertEqual(self.written(), "0102")

    def test_mistakes_are_errors_not_tracebacks(self):
        for words in [["mauve"], ["ansi", "16"], ["rgb", "FF80"],
                      ["ok", "--pattern", "sparkle"], ["ok", "error"]]:
            code, _, err = self.run_set(*words)
            self.assertEqual(code, 1, words)
            self.assertTrue(err, words)
            self.assertNotIn("Traceback", err)
            self.assertEqual(self.written(), "", words)  # nothing was sent

    def test_missing_device(self):
        code, _, err = quiet(usl.main, ["-d", "/nonexistent/hidraw9", "set", "ok"])
        self.assertEqual(code, 1)
        self.assertIn("/nonexistent/hidraw9", err)

    def test_feature_on_a_plain_file_is_a_clean_error(self):
        # a regular file has no HID ioctls: must not crash
        for command in [["status"], ["limit", "40"], ["timeout", "30"],
                        ["bootloader"]]:
            code, _, err = quiet(usl.main, ["-d", self.node] + command)
            self.assertEqual(code, 1, command)
            self.assertIn("device error", err)

    def test_run_argument_checks(self):
        for extra in [["--check", ""], ["--check", "true", "--interval", "0"],
                      ["--check", "true", "--limit", "300"],
                      ["--check", "true", "--timeout", "70000"],
                      ["--check", "true", "--exit-state", "mauve"]]:
            code, _, err = quiet(usl.main, ["run"] + extra)
            self.assertEqual(code, 1, extra)
            self.assertTrue(err, extra)


class InstallTest(unittest.TestCase):
    """`make install` and `make uninstall` into a scratch directory."""

    HOST = os.path.dirname(HERE)

    def make(self, target, destdir):
        import subprocess
        return subprocess.run(
            ["make", "-C", self.HOST, target, "DESTDIR=" + destdir],
            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            universal_newlines=True,
        )

    def files(self, root):
        found = []
        for directory, _, names in os.walk(root):
            for name in names:
                found.append(os.path.relpath(os.path.join(directory, name), root))
        return sorted(found)

    def test_uninstall_removes_only_what_install_put_there(self):
        import shutil
        if shutil.which("make") is None:
            self.skipTest("make not available")
        with tempfile.TemporaryDirectory() as root:
            result = self.make("install", root)
            self.assertEqual(result.returncode, 0, result.stdout)
            installed = self.files(root)
            self.assertEqual(installed, [
                "etc/systemd/system/usb-status-lamp.service",
                "etc/sysusers.d/usb-status-lamp.conf",
                "etc/udev/rules.d/60-usb-status-lamp.rules",
                "usr/local/bin/usb-status-lamp",
                "usr/local/lib/usb-status-lamp/check-systemd.sh",
            ])
            # things the user added next to them
            mine = [
                "usr/local/lib/usb-status-lamp/my-check.sh",
                "etc/usb-status-lamp/my-check.sh",
                "etc/systemd/system/usb-status-lamp.service.d/override.conf",
                "etc/udev/rules.d/99-local.rules",
            ]
            for path in mine:
                full = os.path.join(root, path)
                os.makedirs(os.path.dirname(full), exist_ok=True)
                with open(full, "w") as handle:
                    handle.write("mine\n")

            result = self.make("uninstall", root)
            self.assertEqual(result.returncode, 0, result.stdout)
            self.assertEqual(self.files(root), sorted(mine))

            # with nothing of the user's in it, the directory goes too
            os.remove(os.path.join(root, mine[0]))
            self.make("install", root)
            result = self.make("uninstall", root)
            self.assertEqual(result.returncode, 0, result.stdout)
            self.assertFalse(os.path.exists(
                os.path.join(root, "usr/local/lib/usb-status-lamp")))
            # and uninstalling twice is not an error
            self.assertEqual(self.make("uninstall", root).returncode, 0)

    def test_unit_runs_the_installed_files(self):
        with open(os.path.join(self.HOST, "systemd", "usb-status-lamp.service")) as handle:
            unit = handle.read()
        self.assertIn("/usr/local/bin/usb-status-lamp run", unit)
        self.assertIn("/usr/local/lib/usb-status-lamp/check-systemd.sh", unit)


class ExampleCheckTest(unittest.TestCase):
    """host/examples/check-systemd.sh with a stand-in systemctl."""

    SCRIPT = os.path.join(os.path.dirname(HERE), "examples", "check-systemd.sh")

    def run_with(self, answer):
        with tempfile.TemporaryDirectory() as tmp:
            fake = os.path.join(tmp, "systemctl")
            with open(fake, "w") as handle:
                handle.write("#!/bin/sh\n%s\n" % answer)
            os.chmod(fake, 0o755)
            old = os.environ["PATH"]
            os.environ["PATH"] = tmp + os.pathsep + old
            try:
                light, _, err = quiet(usl.run_check, [self.SCRIPT], 10)
            finally:
                os.environ["PATH"] = old
            return light

    def test_mapping(self):
        if not os.path.exists(self.SCRIPT):
            self.skipTest("example script not found")
        preset = usl.preset_light
        self.assertEqual(self.run_with("echo running"), preset("ok"))
        self.assertEqual(self.run_with("echo degraded; exit 1"), preset("error"))
        self.assertEqual(self.run_with("echo starting; exit 1"), preset("busy"))
        self.assertEqual(self.run_with("echo initializing; exit 1"), preset("busy"))
        self.assertEqual(self.run_with("echo maintenance; exit 1"), preset("maintenance"))
        self.assertEqual(self.run_with("echo stopping; exit 1"), preset("attention"))
        # systemd not answering: write nothing, let the lamp time out
        self.assertIsNone(self.run_with("echo offline; exit 1"))
        self.assertIsNone(self.run_with("exit 1"))


if __name__ == "__main__":
    unittest.main()
