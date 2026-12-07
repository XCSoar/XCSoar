#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright The XCSoar Project

"""Check RunAppImageSignature against images signed the way OBS signs.

Run after "make TARGET=UNIX output/UNIX/bin/RunAppImageSignature".
Set XCSOAR_OBS_APPIMAGE to a published AppImage to check the real key.
"""

import base64
import hashlib
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]


def _crc24(data):
    crc = 0xB704CE
    for byte in data:
        crc ^= byte << 16
        for _ in range(8):
            crc <<= 1
            if crc & 0x1000000:
                crc ^= 0x1864CFB
    return crc & 0xFFFFFF


def _armor(packet):
    text = base64.b64encode(packet).decode()
    lines = [text[i:i + 64] for i in range(0, len(text), 64)]
    checksum = base64.b64encode(_crc24(packet).to_bytes(3, "big")).decode()
    return ("-----BEGIN PGP SIGNATURE-----\nVersion: test\n\n" +
            "\n".join(lines) + f"\n={checksum}\n-----END PGP SIGNATURE-----\n")


def _sections(path):
    """Return {name: (offset, size)} of a little-endian ELF64 file."""
    data = path.read_bytes()
    shoff = int.from_bytes(data[0x28:0x30], "little")
    entsize = int.from_bytes(data[0x3a:0x3c], "little")
    count = int.from_bytes(data[0x3c:0x3e], "little")
    names_index = int.from_bytes(data[0x3e:0x40], "little")

    def header(i):
        base = shoff + i * entsize
        return (int.from_bytes(data[base:base + 4], "little"),
                int.from_bytes(data[base + 0x18:base + 0x20], "little"),
                int.from_bytes(data[base + 0x20:base + 0x28], "little"))

    _, names_offset, _ = header(names_index)
    result = {}
    for i in range(count):
        name, offset, size = header(i)
        start = names_offset + name
        result[data[start:data.index(b"\0", start)].decode()] = (offset, size)
    return result


@unittest.skipUnless(platform.machine() == "x86_64" and
                     all(shutil.which(tool)
                         for tool in ("objcopy", "openssl")),
                     "requires x86_64 with objcopy and openssl")
class AppImageSignatureTest(unittest.TestCase):
    """Sign a disposable ELF the way OBS signs AppImages."""

    def verify(self, image, key=None):
        command = [str(ROOT / "output/UNIX/bin/RunAppImageSignature"),
                   str(image)]
        if key is not None:
            command.append(str(key))
        result = subprocess.run(command, capture_output=True, text=True,
                                timeout=60)
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.strip()

    def sign(self, directory, digest_hex, version):
        if version == 3:
            hashed = b"\x00" + (1700000000).to_bytes(4, "big")
            trailer = hashed
        else:
            hashed = b"\x04\x00\x01\x08\x00\x00"
            trailer = hashed + b"\x04\xff" + len(hashed).to_bytes(4, "big")
        digest = hashlib.sha256(digest_hex + trailer).digest()
        (directory / "digest").write_bytes(digest)
        subprocess.run(["openssl", "pkeyutl", "-sign",
                        "-inkey", str(directory / "key.pem"),
                        "-pkeyopt", "digest:sha256",
                        "-in", str(directory / "digest"),
                        "-out", str(directory / "signature")], check=True)
        signature = (directory / "signature").read_bytes().lstrip(b"\0")
        mpi = (len(signature) * 8 - 8 +
               signature[0].bit_length()).to_bytes(2, "big") + signature
        if version == 3:
            body = (b"\x03\x05" + hashed + b"\x11" * 8 + b"\x01\x08" +
                    digest[:2] + mpi)
        else:
            body = hashed + b"\x00\x00" + digest[:2] + mpi
        return _armor(b"\x89" + len(body).to_bytes(2, "big") + body)

    def test_embedded_signature(self):
        with tempfile.TemporaryDirectory() as temporary:
            directory = Path(temporary)
            for name, size in (("sig", 1024), ("key", 8192)):
                (directory / name).write_bytes(bytes(size))
            subprocess.run(["openssl", "genpkey", "-algorithm", "RSA",
                            "-pkeyopt", "rsa_keygen_bits:2048",
                            "-out", str(directory / "key.pem")],
                           check=True, capture_output=True)
            subprocess.run(["openssl", "pkey",
                            "-in", str(directory / "key.pem"),
                            "-pubout", "-out", str(directory / "public.pem")],
                           check=True)
            image = directory / "image"
            subprocess.run(["objcopy",
                            "--add-section",
                            f".sha256_sig={directory / 'sig'}",
                            "--add-section", f".sig_key={directory / 'key'}",
                            shutil.which("true"), str(image)], check=True)
            offset, size = _sections(image)[".sha256_sig"]
            unsigned = image.read_bytes()
            digest_hex = hashlib.sha256(unsigned).hexdigest().encode()
            public = directory / "public.pem"
            self.assertEqual(self.verify(image, public), "missing")

            def embed(text):
                data = bytearray(unsigned)
                data[offset:offset + size] = text.encode().ljust(size, b"\0")
                image.write_bytes(data)

            for version in (3, 4):
                with self.subTest(version=version):
                    embed(self.sign(directory, digest_hex, version))
                    self.assertEqual(self.verify(image, public), "valid")
                    self.assertEqual(self.verify(image), "invalid")
                    data = bytearray(image.read_bytes())
                    data[100] ^= 1
                    image.write_bytes(data)
                    self.assertEqual(self.verify(image, public), "invalid")

            embed("-----BEGIN PGP SIGNATURE-----\n\n!!!!\n")
            self.assertEqual(self.verify(image, public), "invalid")

            # not an unsigned AppImage, but none at all
            image.write_bytes(b"#!/bin/sh\n" + bytes(100))
            result = subprocess.run(
                [str(ROOT / "output/UNIX/bin/RunAppImageSignature"),
                 str(image)], capture_output=True, text=True, timeout=60)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn("Not an AppImage", result.stderr)

    @unittest.skipUnless(os.environ.get("XCSOAR_OBS_APPIMAGE"),
                         "set XCSOAR_OBS_APPIMAGE to an OBS-signed image")
    def test_obs_signed_image(self):
        self.assertEqual(self.verify(os.environ["XCSOAR_OBS_APPIMAGE"]),
                         "valid")


if __name__ == "__main__":
    unittest.main()
