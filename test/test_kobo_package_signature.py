#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright The XCSoar Project

"""Check tools/sign_kobo_package.py against RunKoboPackage.

Run after "make TARGET=UNIX output/UNIX/bin/RunKoboPackage".  Set
XCSOAR_KOBO_PACKAGE to a real KoboRoot.tgz to sign that one as well.
"""

import io
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SIGN = ROOT / "tools" / "sign_kobo_package.py"
RUN = ROOT / "output" / "UNIX" / "bin" / "RunKoboPackage"


def make_package(path):
    with tarfile.open(path, "w:gz", format=tarfile.GNU_FORMAT) as tar:
        data = b"#!/bin/sh\necho xcsoar\n"
        info = tarfile.TarInfo("./opt/xcsoar/bin/xcsoar")
        info.size = len(data)
        info.mode = 0o755
        tar.addfile(info, io.BytesIO(data))


@unittest.skipUnless(RUN.exists() and shutil.which("openssl"),
                     "needs RunKoboPackage and openssl")
class SignatureTest(unittest.TestCase):
    def setUp(self):
        self.directory = Path(tempfile.mkdtemp())
        self.key = self.directory / "key.pem"
        subprocess.run(["openssl", "genpkey", "-algorithm", "ed25519",
                        "-out", self.key], check=True)
        self.public = subprocess.run(
            [SIGN, "--public-key", self.key], check=True,
            capture_output=True, text=True).stdout.strip()

    def tearDown(self):
        shutil.rmtree(self.directory)

    def sign(self, source):
        signed = self.directory / "signed.tgz"
        subprocess.run([SIGN, self.key, source, signed], check=True)
        return signed

    def check(self, package, key=None):
        return subprocess.run([RUN, package, key or self.public],
                              check=True, capture_output=True,
                              text=True).stdout.strip()

    def test_round_trip(self):
        package = self.directory / "KoboRoot.tgz"
        make_package(package)
        self.assertEqual(self.check(package), "missing")

        signed = self.sign(package)
        self.assertEqual(self.check(signed), "valid")
        self.assertEqual(self.check(signed, "00" * 32), "invalid")

        data = bytearray(signed.read_bytes())
        data[-20] ^= 1
        changed = self.directory / "changed.tgz"
        changed.write_bytes(data)
        self.assertEqual(self.check(changed), "invalid")

    def test_unpack_signed(self):
        """gunzip skips the signature, so the firmware unpacks a signed
        package like any other"""
        package = self.directory / "KoboRoot.tgz"
        make_package(package)
        signed = self.sign(package)
        for tool in (["tar", "tzf"], ["busybox", "tar", "tzf"]):
            if shutil.which(tool[0]):
                listing = subprocess.run(tool + [signed], check=True,
                                         capture_output=True,
                                         text=True).stdout
                self.assertIn("opt/xcsoar/bin/xcsoar", listing)

    def test_refuse_signed(self):
        package = self.directory / "KoboRoot.tgz"
        make_package(package)
        signed = self.sign(package)
        result = subprocess.run([SIGN, self.key, signed,
                                 self.directory / "again.tgz"],
                                capture_output=True)
        self.assertNotEqual(result.returncode, 0)

    @unittest.skipUnless(os.environ.get("XCSOAR_KOBO_PACKAGE"),
                         "XCSOAR_KOBO_PACKAGE not set")
    def test_real_package(self):
        signed = self.sign(Path(os.environ["XCSOAR_KOBO_PACKAGE"]))
        program = self.directory / "xcsoar"
        self.assertEqual(subprocess.run(
            [RUN, signed, self.public, program], check=True,
            capture_output=True, text=True).stdout.strip(), "valid")
        self.assertGreater(program.stat().st_size, 1024 * 1024)


if __name__ == "__main__":
    unittest.main()
