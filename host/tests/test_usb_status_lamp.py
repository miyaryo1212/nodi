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

    TABLE = [row[0] for row in usl.PATTERNS]

    def __init__(self):
        self.protocol = usl.PROTOCOL_VERSION
        self.state = 0
        self.flags = usl.FLAG_BOOT
        self.brightness = 32
        self.timeout = 60
        self.writes = []
        self.bootloader = False
        self.unplugged = False
        self.closed = False

    # transport interface
    def write_output(self, data):
        if self.unplugged:
            raise OSError(19, "No such device")
        assert len(data) == usl.OUTPUT_REPORT_SIZE
        self.state = data[0]
        self.flags = 0 if data[0] in self.TABLE else usl.FLAG_UNDEFINED
        self.writes.append(data[0])

    def get_feature(self, length):
        if self.unplugged:
            raise OSError(19, "No such device")
        shown = self.state
        if self.flags & (usl.FLAG_STALE | usl.FLAG_UNDEFINED):
            shown = usl.PATTERN_UNKNOWN
        elif self.flags & usl.FLAG_BOOT:
            shown = usl.PATTERN_BOOT
        report = bytes(
            [
                self.state,
                shown,
                self.flags,
                self.brightness,
                self.timeout & 0xFF,
                self.timeout >> 8,
                self.protocol,
                0,
            ]
        )
        return report[:length]

    def set_feature(self, data):
        if self.unplugged:
            raise OSError(19, "No such device")
        assert len(data) == usl.FEATURE_REPORT_SIZE
        self.brightness = data[usl.FEAT_BRIGHTNESS]
        self.timeout = data[usl.FEAT_TIMEOUT_L] | (data[usl.FEAT_TIMEOUT_H] << 8)
        if (data[usl.FEAT_PROTOCOL], data[usl.FEAT_COMMAND]) == usl.BOOTLOADER_MAGIC:
            self.bootloader = True

    def close(self):
        self.closed = True


def quiet(function, *args, **kwargs):
    """Call function, returning (result, stdout, stderr)."""
    out, err = io.StringIO(), io.StringIO()
    with redirect_stdout(out), redirect_stderr(err):
        result = function(*args, **kwargs)
    return result, out.getvalue(), err.getvalue()


class PatternTextTest(unittest.TestCase):
    def test_basic_numbers_are_the_agreed_colours(self):
        # 0 off, 1 green, 2 blue, 3 yellow, 4 red: fixed
        for number, color in enumerate(["off", "green", "blue", "yellow", "red"]):
            row = usl.find_pattern(number)
            self.assertEqual((row[2], row[3]), (color, "solid"), number)
            self.assertEqual(usl.parse_state(color), number)

    def test_names(self):
        self.assertEqual(usl.parse_state("off"), 0)
        self.assertEqual(usl.parse_state("ok"), 1)
        self.assertEqual(usl.parse_state("maintenance"), 2)
        self.assertEqual(usl.parse_state("warning"), 3)
        self.assertEqual(usl.parse_state("error"), 4)
        self.assertEqual(usl.parse_state(" OK \n"), 1)
        self.assertEqual(usl.parse_state("unknown"), 0xFF)
        self.assertEqual(usl.parse_state("boot"), 0xFE)

    def test_every_row_by_name_look_and_number(self):
        for number, name, color, mode, _ in usl.PATTERNS:
            look = usl.appearance(color, mode)
            self.assertEqual(usl.parse_state(name), number)
            self.assertEqual(usl.parse_state(look), number, look)
            self.assertEqual(usl.parse_state(str(number)), number)
            self.assertEqual(usl.parse_state("0x%02X" % number), number)
            self.assertIn(mode, usl.MODES)

    def test_looks(self):
        critical = usl.parse_state("critical")
        self.assertEqual(usl.find_pattern(critical)[2:4], ("red", "fast"))
        for text in ["red-fast", "red:fast", "red fast", "Red_Fast", "RED : FAST"]:
            self.assertEqual(usl.parse_state(text), critical, text)

    def test_names_and_looks_are_unambiguous(self):
        names = [row[1] for row in usl.PATTERNS]
        looks = [usl.appearance(row[2], row[3]) for row in usl.PATTERNS]
        numbers = [row[0] for row in usl.PATTERNS]
        self.assertEqual(len(set(names)), len(names))
        self.assertEqual(len(set(looks)), len(looks))
        self.assertEqual(len(set(numbers)), len(numbers))
        # a name never means something else as a look
        for number, name, _, _, _ in usl.PATTERNS:
            self.assertEqual(usl._names()[name], number)
        # and a name is never read as a number
        for name in names + looks:
            with self.assertRaises(ValueError):
                int(name, 0)

    def test_names_with_underscores(self):
        # a row added later may be called backup_failed
        usl.PATTERNS.append((9, "backup_failed", "orange", "blink", ""))
        self.addCleanup(usl.PATTERNS.pop)
        for text in ["backup_failed", "backup-failed", "Backup Failed", "9",
                     "orange-blink"]:
            self.assertEqual(usl.parse_state(text), 9, text)
        self.assertEqual(usl.describe_state(9), "backup_failed (9, orange-blink)")

    def test_numbers_without_a_row_are_passed_on(self):
        # newer firmware may know rows this tool does not
        self.assertEqual(usl.parse_state("200"), 200)
        self.assertEqual(usl.parse_state("0xC8"), 200)
        self.assertEqual(usl.parse_state("255"), 255)

    def test_rejects(self):
        for text in ["", "   ", "mauve", "green-fast", "ok now", "256", "-1",
                     "red:sparkle", "0x100", "1.5"]:
            with self.assertRaises(usl.LampError, msg=text):
                usl.parse_state(text)

    def test_describe(self):
        self.assertEqual(usl.describe_state(1), "ok (1, green)")
        self.assertEqual(usl.describe_state(5), "critical (5, red-fast)")
        self.assertEqual(usl.describe_state(0), "off (0, off)")
        self.assertEqual(usl.describe_state(0xFF), "unknown (255, purple-blink)")
        self.assertEqual(usl.describe_state(200), "200 (not in the table)")


class FirmwareAgreementTest(unittest.TestCase):
    """The table here and the one in the firmware must not drift apart."""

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

    def test_pattern_table(self):
        text = self.read("config.h")
        rows = re.findall(
            r"^\s*PATTERN\((0x[0-9A-Fa-f]+|\d+),\s*(\w+),\s*(\w+),\s*(\w+)\)",
            text, re.M,
        )
        firmware = [
            (int(number, 0), name, color.lower(), mode.lower())
            for number, name, color, mode in rows
        ]
        self.assertGreaterEqual(len(firmware), 7)
        self.assertEqual(firmware, [row[:4] for row in usl.PATTERNS])
        # every colour and mode a row uses is defined
        for _, _, color, mode in firmware:
            self.assertRegex(text, r"#define\s+COLOR_%s\b" % color.upper())
            self.assertRegex(text, r"#define\s+MODE_%s\b" % mode.upper())
        modes = re.findall(r"^#define\s+MODE_(\w+)\s+\d+", text, re.M)
        self.assertEqual(tuple(m.lower() for m in modes), usl.MODES)
        # the two patterns the lamp shows by itself
        self.assertRegex(text, r"#define\s+STATE_BOOT\s+PATTERN_boot\b")
        self.assertRegex(text, r"#define\s+STATE_UNKNOWN\s+PATTERN_unknown\b")
        self.assertEqual(usl.parse_state("boot"), usl.PATTERN_BOOT)
        self.assertEqual(usl.parse_state("unknown"), usl.PATTERN_UNKNOWN)

    def test_usb_identity(self):
        config = self.defines("config.h")
        self.assertEqual(config["USB_VID"], usl.USB_VID)
        self.assertEqual(config["USB_PID"], usl.USB_PID)
        name = re.search(
            r'#define\s+USB_STR_PRODUCT\s+"([^"]*)"', self.read("config.h")
        ).group(1)
        self.assertEqual(name, usl.PRODUCT_NAME)

    def test_reports(self):
        protocol = self.defines("protocol.h")
        for key in ["PROTOCOL_VERSION", "OUTPUT_REPORT_SIZE",
                    "FEATURE_REPORT_SIZE", "FEAT_STATE", "FEAT_SHOWN",
                    "FEAT_FLAGS", "FEAT_BRIGHTNESS", "FEAT_TIMEOUT_L",
                    "FEAT_TIMEOUT_H", "FEAT_PROTOCOL", "FEAT_COMMAND"]:
            self.assertEqual(protocol[key], getattr(usl, key), key)
        self.assertEqual(protocol["LAMP_FLAG_STALE"], usl.FLAG_STALE)
        self.assertEqual(protocol["LAMP_FLAG_BOOT"], usl.FLAG_BOOT)
        self.assertEqual(protocol["LAMP_FLAG_UNDEFINED"], usl.FLAG_UNDEFINED)
        self.assertEqual(
            (protocol["BOOTLOADER_MAGIC_6"], protocol["BOOTLOADER_MAGIC_7"]),
            usl.BOOTLOADER_MAGIC,
        )


class HidrawTest(unittest.TestCase):
    def test_ioctl_numbers(self):
        # values of HIDIOCSFEATURE(9) / HIDIOCGFEATURE(9) from <linux/hidraw.h>
        self.assertEqual(usl.HIDIOCSFEATURE(9), 0xC0094806)
        self.assertEqual(usl.HIDIOCGFEATURE(9), 0xC0094807)

    def test_write_has_report_id_prefix(self):
        with tempfile.TemporaryDirectory() as tmp:
            node = os.path.join(tmp, "hidraw0")
            open(node, "wb").close()
            transport = usl.HidrawTransport(node)
            usl.Lamp(transport).write_state(0x14)
            transport.close()
            with open(node, "rb") as handle:
                self.assertEqual(handle.read(), b"\x00\x14")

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


class LampTest(unittest.TestCase):
    def setUp(self):
        self.device = FakeLampDevice()
        self.lamp = usl.Lamp(self.device)

    def test_status(self):
        status = self.lamp.status()
        self.assertTrue(status.waiting)
        self.assertFalse(status.stale)
        self.assertEqual(status.brightness, 32)
        self.assertEqual(status.timeout, 60)
        text = "\n".join(status.lines())
        self.assertIn("showing:    boot (254, white-breathe): waiting", text)
        self.lamp.write_state(5)
        status = self.lamp.status()
        self.assertEqual((status.state, status.shown, status.flags), (5, 5, 0))
        text = "\n".join(status.lines())
        self.assertIn("showing:    critical (5, red-fast)\n", text)
        self.assertIn("last write: critical (5, red-fast)", text)
        self.assertIn("60 s", text)
        self.assertNotIn("note:", text)

    def test_status_says_unknown(self):
        self.lamp.write_state(1)
        self.device.flags = usl.FLAG_STALE
        text = "\n".join(self.lamp.status().lines())
        self.assertIn("showing:    unknown (255, purple-blink): no update", text)
        self.assertIn("last write: ok (1, green)", text)

    def test_status_names_a_write_the_lamp_did_not_understand(self):
        self.lamp.write_state(200)
        status = self.lamp.status()
        self.assertTrue(status.undefined)
        text = "\n".join(status.lines())
        self.assertIn("showing:    unknown (255, purple-blink): the last write "
                      "is not a pattern", text)
        self.assertIn("last write: 200 (not in the table)", text)

    def test_status_warns_about_old_firmware(self):
        self.device.protocol = 1
        text = "\n".join(self.lamp.status().lines())
        self.assertIn("protocol:   1", text)
        self.assertIn("note:       this tool speaks protocol 2", text)

    def test_configure_keeps_the_other_setting(self):
        self.lamp.configure(brightness=100)
        self.assertEqual((self.device.brightness, self.device.timeout), (100, 60))
        self.lamp.configure(timeout=300)
        self.assertEqual((self.device.brightness, self.device.timeout), (100, 300))
        self.lamp.configure(timeout=0)
        self.assertEqual(self.device.timeout, 0)
        self.assertIn("off", "\n".join(self.lamp.status().lines()))
        self.assertFalse(self.device.bootloader)

    def test_configure_range(self):
        for kwargs in [{"brightness": 256}, {"brightness": -1},
                       {"timeout": 65536}, {"timeout": -1}]:
            with self.assertRaises(usl.LampError):
                self.lamp.configure(**kwargs)
        self.assertEqual((self.device.brightness, self.device.timeout), (32, 60))

    def test_bootloader(self):
        self.lamp.configure(brightness=7)
        self.assertFalse(self.device.bootloader)
        self.lamp.enter_bootloader()
        self.assertTrue(self.device.bootloader)
        self.assertEqual(self.device.brightness, 7)

    def test_short_report(self):
        self.device.get_feature = lambda length: b"\x00\x00"
        with self.assertRaises(usl.LampError):
            self.lamp.status()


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

    def test_writes_what_the_check_prints(self):
        runner = self.runner("echo critical")
        state, _, err = quiet(runner.step)
        self.assertEqual(state, 5)
        self.assertEqual(self.device.writes, [5])
        self.assertIn("critical (5, red-fast)", err)

    def test_check_may_print_a_number_or_a_look(self):
        for body, expected in [("echo 4", 4), ("echo 0x07", 7),
                               ("echo red-fast", 5), ("echo yellow", 3),
                               ("echo 200", 200)]:
            self.device.writes.clear()
            state, _, _ = quiet(self.runner(body).step)
            self.assertEqual(state, expected, body)
            self.assertEqual(self.device.writes, [expected], body)

    def test_rewrites_every_round(self):
        # the repeated write is the heartbeat that keeps the lamp from
        # declaring the host unknown
        runner = self.runner("echo ok")
        for _ in range(5):
            quiet(runner.step)
        self.assertEqual(self.device.writes, [1, 1, 1, 1, 1])
        self.assertEqual(self.opens, 1)

    def test_only_first_line_counts(self):
        runner = self.runner("echo warning; echo 'details for the log'")
        quiet(runner.step)
        self.assertEqual(self.device.writes, [0x03])

    def test_failed_check_writes_nothing(self):
        for body in ["exit 1", "echo ok; exit 3", "echo", "echo mauve",
                     "echo 256", "echo oops >&2; exit 2"]:
            self.device.writes.clear()
            runner = self.runner(body)
            state, _, err = quiet(runner.step)
            self.assertIsNone(state, body)
            self.assertEqual(self.device.writes, [], body)
            self.assertTrue(err, body)

    def test_missing_check_command(self):
        runner = usl.Runner(["/nonexistent/check"], opener=self.opener,
                            sleep=lambda seconds: None)
        state, _, err = quiet(runner.step)
        self.assertIsNone(state)
        self.assertIn("failed to start", err)

    def test_hung_check_times_out(self):
        runner = self.runner("sleep 30; echo ok", check_timeout=0.3)
        state, _, err = quiet(runner.step)
        self.assertIsNone(state)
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
        state, _, err3 = quiet(runner.step)
        self.assertEqual(state, 1)
        self.assertIn("lamp found", err3)

    def test_reconnects_after_unplug(self):
        runner = self.runner("echo ok", brightness=50, timeout=120)
        quiet(runner.step)
        self.assertEqual((self.device.brightness, self.device.timeout), (50, 120))
        self.device.unplugged = True
        state, _, err = quiet(runner.step)
        self.assertIsNone(state)
        self.assertIn("lost the lamp", err)
        self.assertTrue(self.device.closed)
        # plugged back in: power-up defaults, which must be applied again
        self.device.unplugged = False
        self.device.brightness, self.device.timeout = 32, 60
        state, _, _ = quiet(runner.step)
        self.assertEqual(state, 1)
        self.assertEqual((self.device.brightness, self.device.timeout), (50, 120))
        self.assertEqual(self.opens, 2)

    def test_loop_stops_and_leaves_exit_state(self):
        sleeps = []
        runner = self.runner("echo ok", interval=20)

        def sleep(seconds):
            sleeps.append(seconds)
            if len(sleeps) == 45:
                runner.stop()

        runner.sleep = sleep
        quiet(runner.loop, usl.parse_state("off"))
        # 20 s between checks, in 1 s steps so that a signal is noticed
        self.assertEqual(self.device.writes, [1, 1, 1, 0])
        self.assertTrue(all(seconds <= 1.0 for seconds in sleeps))

    def test_loop_without_exit_state_leaves_the_last_one(self):
        runner = self.runner("echo error")
        runner.sleep = lambda seconds: runner.stop()
        quiet(runner.loop)
        self.assertEqual(self.device.writes, [4])


class CommandLineTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.node = os.path.join(self.tmp.name, "hidraw0")
        open(self.node, "wb").close()

    def written(self):
        with open(self.node, "rb") as handle:
            return handle.read()

    def test_set(self):
        code, _, err = quiet(usl.main, ["-d", self.node, "set", "error"])
        self.assertEqual(code, 0)
        self.assertEqual(err, "")
        self.assertEqual(self.written(), b"\x00\x04")

    def test_set_by_number_and_by_look(self):
        for words, expected in [(["4"], 4), (["0x05"], 5), (["red"], 4),
                                (["red", "fast"], 5), (["red-fast"], 5),
                                (["blue:breathe"], 7)]:
            code, _, _ = quiet(usl.main, ["-d", self.node, "set"] + words)
            self.assertEqual(code, 0, words)
            self.assertEqual(self.written(), bytes([0, expected]), words)

    def test_set_number_without_a_row_warns_but_writes(self):
        code, _, err = quiet(usl.main, ["-d", self.node, "set", "200"])
        self.assertEqual(code, 0)
        self.assertIn("200 is not in this tool's table", err)
        self.assertEqual(self.written(), bytes([0, 200]))

    def test_patterns(self):
        code, out, _ = quiet(usl.main, ["patterns"])
        self.assertEqual(code, 0)
        lines = out.strip().splitlines()
        self.assertEqual(len(lines), len(usl.PATTERNS))
        self.assertRegex(lines[1], r"^\s*1\s+0x01\s+ok\s+green\s")
        self.assertRegex(lines[-1], r"^\s*255\s+0xFF\s+unknown\s+purple-blink\s")

    def test_off(self):
        # (each run opens the stand-in file afresh and writes at its start)
        quiet(usl.main, ["-d", self.node, "set", "busy"])
        self.assertEqual(self.written(), b"\x00\x07")
        quiet(usl.main, ["-d", self.node, "off"])
        self.assertEqual(self.written(), b"\x00\x00")

    def test_device_from_environment(self):
        os.environ["USB_STATUS_LAMP_DEVICE"] = self.node
        self.addCleanup(os.environ.pop, "USB_STATUS_LAMP_DEVICE")
        code, _, _ = quiet(usl.main, ["set", "ok"])
        self.assertEqual(code, 0)
        self.assertEqual(self.written(), b"\x00\x01")

    def test_bad_colour_is_an_error_not_a_traceback(self):
        code, _, err = quiet(usl.main, ["-d", self.node, "set", "mauve"])
        self.assertEqual(code, 1)
        self.assertIn("mauve", err)
        self.assertNotIn("Traceback", err)
        self.assertEqual(self.written(), b"")

    def test_missing_device(self):
        code, _, err = quiet(usl.main, ["-d", "/nonexistent/hidraw9", "set", "ok"])
        self.assertEqual(code, 1)
        self.assertIn("/nonexistent/hidraw9", err)

    def test_feature_on_a_plain_file_is_a_clean_error(self):
        # a regular file has no HID ioctls: must not crash
        code, _, err = quiet(usl.main, ["-d", self.node, "status"])
        self.assertEqual(code, 1)
        self.assertIn("device error", err)

    def test_run_argument_checks(self):
        for extra in [["--check", ""], ["--check", "true", "--interval", "0"],
                      ["--check", "true", "--brightness", "300"],
                      ["--check", "true", "--exit-state", "mauve"]]:
            code, _, err = quiet(usl.main, ["run"] + extra)
            self.assertEqual(code, 1, extra)
            self.assertTrue(err, extra)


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
                state, _, err = quiet(usl.run_check, [self.SCRIPT], 10)
            finally:
                os.environ["PATH"] = old
            return state

    def test_mapping(self):
        if not os.path.exists(self.SCRIPT):
            self.skipTest("example script not found")
        self.assertEqual(self.run_with("echo running"), usl.parse_state("ok"))
        self.assertEqual(self.run_with("echo degraded; exit 1"), usl.parse_state("error"))
        self.assertEqual(self.run_with("echo starting; exit 1"), usl.parse_state("busy"))
        self.assertEqual(self.run_with("echo initializing; exit 1"), usl.parse_state("busy"))
        self.assertEqual(self.run_with("echo maintenance; exit 1"), usl.parse_state("maintenance"))
        self.assertEqual(self.run_with("echo stopping; exit 1"), usl.parse_state("attention"))
        # systemd not answering: write nothing, let the lamp time out
        self.assertIsNone(self.run_with("echo offline; exit 1"))
        self.assertIsNone(self.run_with("exit 1"))


if __name__ == "__main__":
    unittest.main()
