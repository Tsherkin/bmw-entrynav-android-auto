# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline tests. Both adb and the IPv4 socket are fakes."""

import contextlib
import io
import struct
import subprocess
import unittest
from unittest.mock import patch

import phone_check as check


class PhoneCheck(unittest.TestCase):
    def setUp(self):
        self.listing = "List of devices attached\nprivate-id\tdevice\n"
        self.forwarded = "private-id tcp:49152 tcp:5277\nother tcp:49153 tcp:5277"
        self.calls = []
        self.prefix = ["local-wrapper", "-s", "private-id", "forward"]
        self.remove = self.prefix + ["--remove", "tcp:49152"]
        self.enterContext(patch.dict(check.os.environ, {"ANDROID_SERIAL": ""}))
        self.enterContext(patch.object(check.subprocess, "run", self.fake_adb))
        self.socket = self.enterContext(patch.object(check.socket, "socket"))
        self.conn = self.socket.return_value.__enter__.return_value

    def fake_adb(self, cmd, **kwargs):
        self.assertEqual(kwargs["timeout"], check.TIMEOUT)
        self.calls.append(cmd)
        if cmd == ["local-wrapper", "devices"]:
            output = self.listing
        elif cmd == self.prefix + ["--no-rebind", "tcp:0", "tcp:5277"]:
            output = "49152\n"
        elif cmd == self.prefix + ["--list"]:
            output = self.forwarded
        elif cmd == self.remove:
            output = ""
        else:
            self.fail("Unexpected adb command")
        return subprocess.CompletedProcess(cmd, 0, output.encode())

    def invoke(self, expected):
        output = io.StringIO()
        with contextlib.redirect_stdout(output), contextlib.redirect_stderr(output):
            self.assertEqual(check.main(["--adb", "local-wrapper"]), expected)
        self.assertNotIn("private-id", output.getvalue())
        return output.getvalue()

    def test_fragmented_reply(self):
        data = bytes.fromhex("00 03 00 08 00 02 00 01 00 07 00 00")
        self.conn.recv.side_effect = [bytes([b]) for b in data]
        self.assertIn("1.7, status 0, supported by receiver yes", self.invoke(0))
        self.socket.assert_called_once_with(check.socket.AF_INET, check.socket.SOCK_STREAM)
        self.conn.connect.assert_called_once_with(("127.0.0.1", 49152))
        self.conn.sendall.assert_called_once_with(bytes.fromhex("00030006000100010001"))
        self.assertEqual(self.calls[-1], self.remove)

    def test_refused_or_unknown_version(self):
        for major, minor, status in [(1, 1, 65535), (1, 8, 0), (2, 1, 0)]:
            self.conn.recv.side_effect = [b"\x00\x03\x00\x08", struct.pack(">4H", 2, major, minor, status)]
            self.assertIn("supported by receiver no", self.invoke(1))
            self.assertEqual(self.calls[-1], self.remove)

    def test_ambiguous_offline_or_unauthorized(self):
        for rows in ("", "private-id offline", "private-id unauthorized", "a device\nb device"):
            self.listing = rows
            self.invoke(1)
            self.assertEqual(self.calls[-1], ["local-wrapper", "devices"])
        self.socket.assert_not_called()

    def test_invalid_or_interrupted_replies_still_clean_up(self):
        header = b"\x00\x03\x00\x08"
        for reply in ([b""], [header, b"\x00", b""], [TimeoutError()],
                      [b"\x00\x03\x00\x09"], [header, bytes(8)]):
            self.conn.recv.side_effect = reply
            self.invoke(1)
            self.assertEqual(self.calls[-1], self.remove)

    def test_never_remove_reassigned_mapping(self):
        self.listing += "other device\n"
        self.forwarded = "other tcp:49152 tcp:5277\nprivate-id tcp:49151 tcp:5277"
        self.conn.recv.side_effect = [bytes.fromhex("00030008"), bytes.fromhex("0002000100010000")]
        with patch.dict(check.os.environ, {"ANDROID_SERIAL": "private-id"}):
            self.assertIn("1.1, status 0", self.invoke(0))
        self.assertEqual(self.calls[-1], self.prefix + ["--list"])
        self.assertNotIn(self.remove, self.calls)

    def test_adb_failure_redacts_serial(self):
        with patch.object(check.subprocess, "run", side_effect=subprocess.TimeoutExpired("private-id", 1)):
            self.assertIn("timed out", self.invoke(1))
        self.socket.assert_not_called()
