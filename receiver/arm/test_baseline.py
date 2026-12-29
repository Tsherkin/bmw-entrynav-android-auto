# SPDX-License-Identifier: GPL-3.0-or-later
import unittest

from check_baseline import audit


class AuditTest(unittest.TestCase):
    def setUp(self):
        self.symbol = {"name": "example", "weak": False, "version": "V1", "provider": "libx.so"}
        self.report = {
            "candidate": {"machine": "EM_ARM", "bits": 32, "little_endian": True,
                          "flags": 0x5000400, "needed": ["libx.so"]},
            "arm_attributes": "Tag_CPU_arch: v7", "passed": True,
            "missing_dependencies": [], "unresolved_strong_imports": [],
            "incompatible_architecture": [],
            "dependency_closure": [{"path": "/lib/libx.so.1", "soname": "libx.so"}],
            "import_resolution": [
                {"import": self.symbol, "providers": [{"file": "/lib/libx.so.1", "version": "V1"}]},
                {"import": {"weak": True}, "providers": []},
            ],
        }

    def test_soname_and_optional_import(self):
        audit(self.report, 1)

    def test_wrong_version_or_provider(self):
        for key in ("version", "provider"):
            with self.subTest(key=key), self.assertRaisesRegex(ValueError, "example"):
                self.report["import_resolution"][0]["import"] = {**self.symbol, key: "other"}
                audit(self.report, 1)

    def test_missing_import_even_with_pass_flag(self):
        self.report["import_resolution"].pop(0)
        with self.assertRaisesRegex(ValueError, "found 0"):
            audit(self.report, 1)

    def test_soft_float(self):
        self.report["candidate"]["flags"] = 0x5000200
        with self.assertRaisesRegex(ValueError, "hard-float"):
            audit(self.report, 1)
