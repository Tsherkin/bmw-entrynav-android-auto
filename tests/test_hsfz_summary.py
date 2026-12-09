# SPDX-License-Identifier: GPL-3.0-or-later
"""Entirely fabricated framing fixtures; no vehicle traffic."""
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

spec = importlib.util.spec_from_file_location("summary", Path(__file__).resolve().parents[1] / "tools/hsfz_summary.py")
summary = importlib.util.module_from_spec(spec)
spec.loader.exec_module(summary)


def frame(control, body=b""):
    return len(body).to_bytes(4, "big") + control.to_bytes(2, "big") + body


class SummaryTests(unittest.TestCase):
    def test_empty(self):
        self.assertEqual(summary.summarize(b"")["frames"], 0)

    def test_categories_without_payload_disclosure(self):
        payload = b"fabricated-private-marker"
        data = frame(1, b"\x01\x02" + payload) + frame(2, b"\x02\x01") + frame(18)
        self.assertEqual(summary.summarize(data), {"frames": 3, "diagnostic": 1, "acknowledgement": 1, "other": 1})
        self.assertNotIn(payload.decode(), str(summary.summarize(data)))

    def test_unknown_control(self):
        self.assertEqual(summary.summarize(frame(65535, b"ignored"))["other"], 1)

    def test_truncated_header(self):
        for size in range(1, 6):
            with self.subTest(size=size), self.assertRaises(ValueError):
                summary.summarize(bytes(size))

    def test_truncated_body(self):
        with self.assertRaises(ValueError):
            summary.summarize(frame(1, b"\x01\x02\x03")[:-1])

    def test_missing_addresses(self):
        for control in (1, 2):
            for body in (b"", b"\x01"):
                with self.subTest(control=control, body=body), self.assertRaises(ValueError):
                    summary.summarize(frame(control, body))

    def test_frame_limit(self):
        with self.assertRaises(ValueError):
            summary.summarize(frame(18, bytes(summary.MAX_FRAME_BODY + 1)))

    def test_input_limit(self):
        with self.assertRaises(ValueError):
            summary.summarize(bytes(summary.MAX_INPUT + 1))

    def test_trailing_fragment(self):
        with self.assertRaises(ValueError):
            summary.summarize(frame(18) + b"\x00")

    def test_cli_saved_file(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "synthetic-stream"
            source.write_bytes(frame(1, b"\x01\x02private-marker"))
            result = subprocess.run([sys.executable, "-B", spec.origin, str(source)], capture_output=True, text=True, timeout=5)
            self.assertEqual(result.returncode, 0)
            self.assertEqual(json.loads(result.stdout)["diagnostic"], 1)
            self.assertNotIn("private-marker", result.stdout + result.stderr)
            self.assertEqual(source.read_bytes(), frame(1, b"\x01\x02private-marker"))

    def test_cli_rejects_nonregular_and_missing_files(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "file").write_bytes(frame(18))
            (root / "link").symlink_to(root / "file")
            os.mkfifo(root / "fifo")
            for name in ("link", "fifo", "missing"):
                with self.subTest(name=name):
                    result = subprocess.run([sys.executable, "-B", spec.origin, str(root / name)], capture_output=True, text=True, timeout=5)
                    self.assertEqual(result.returncode, 2)
                    self.assertEqual(result.stdout, "")
                    self.assertNotIn(str(root), result.stderr)


if __name__ == "__main__":
    unittest.main()
