#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright The XCSoar Project

"""Check tools/software_update_entry.py."""

import hashlib
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from software_update_entry import make_entry

URL = "https://download.xcsoar.org/releases/7.48/"


class Test(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.data = b"not really an AppImage"

    def tearDown(self):
        self.dir.cleanup()

    def package(self, name):
        path = Path(self.dir.name) / name
        path.write_bytes(self.data)
        return str(path)

    def test_appimage(self):
        name = "XCSoar-7.48-aarch64.AppImage"
        entry = make_entry(self.package(name), "UNIX", "7.48",
                           URL + name, "aarch64")
        self.assertIn("name = xcsoar-UNIX-aarch64\n", entry)
        self.assertIn("architecture = aarch64\n", entry)
        self.assertIn(f"package-size = {len(self.data)}\n", entry)
        self.assertTrue(entry.endswith(
            f"sha256 = {hashlib.sha256(self.data).hexdigest()}\n"))

    def test_kobo(self):
        name = "KoboRoot-7.48.tgz"
        entry = make_entry(self.package(name), "KOBO", "7.48", URL + name)
        self.assertIn("target = KOBO\n", entry)
        self.assertNotIn("architecture", entry)

    def test_refused(self):
        name = "XCSoar-7.48-x86_64.AppImage"
        path = self.package(name)
        for args in (("UNIX", "7.48", URL + name, "aarch64"),
                     ("UNIX", "7.47", URL + name, "x86_64"),
                     ("UNIX", "7.48", URL + name, None),
                     ("UNIX", "7.48", URL + "other.AppImage", "x86_64"),
                     ("UNIX", "7.48", "ftp://host/" + name, "x86_64"),
                     ("UNIX", "7.48", "HTTPS://host/" + name, "x86_64"),
                     ("KOBO", "7.48-rc1", URL + name, None),
                     ("KOBO", "4294967296.0", URL + name, None)):
            with self.assertRaises(ValueError, msg=args):
                make_entry(path, *args)

        self.data = b""
        with self.assertRaises(ValueError):
            make_entry(self.package("KoboRoot.tgz"), "KOBO", "7.48",
                       URL + "KoboRoot.tgz")


if __name__ == "__main__":
    unittest.main()
