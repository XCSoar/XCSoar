#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright The XCSoar Project

"""Sign a KoboRoot.tgz for the XCSoar Kobo updater.

  sign_kobo_package.py KEY.pem INPUT.tgz OUTPUT.tgz
  sign_kobo_package.py --public-key KEY.pem

KEY.pem is an Ed25519 private key ("openssl genpkey -algorithm
ed25519").  The signature goes into the gzip header, as one "XS"
subfield of the FEXTRA field, which gunzip and the Kobo firmware skip.
The signed message is a fixed context string followed by the SHA-256
of everything after the header; see src/Update/Kobo/Package.hpp.

--public-key prints the public key in hex, for "make
KOBO_SIGNING_KEY=...".  Needs OpenSSL 3.
"""

import hashlib
import subprocess
import sys
import tempfile
from pathlib import Path

CONTEXT = b"XCSoar KoboRoot.tgz signature v1\n"
FHCRC, FEXTRA, FNAME, FCOMMENT = 0x02, 0x04, 0x08, 0x10


def public_key(key):
    der = subprocess.run(["openssl", "pkey", "-in", key, "-pubout",
                          "-outform", "DER"],
                         check=True, capture_output=True).stdout
    # the raw Ed25519 key is the end of the SubjectPublicKeyInfo
    return der[-32:]


def split_header(data):
    """Return the fixed part of the gzip header and what follows the
    whole header."""
    if len(data) < 10 or data[:3] != b"\x1f\x8b\x08":
        raise ValueError("not a gzip file")
    flags = data[3]
    if flags & (FHCRC | FEXTRA) or flags & 0xe0:
        raise ValueError("unsupported gzip header (already signed?)")
    position = 10
    for flag in (FNAME, FCOMMENT):
        if flags & flag:
            position = data.index(b"\0", position) + 1
    return data[:10], data[position:]


def sign(key, data):
    fixed, body = split_header(data)
    message = CONTEXT + hashlib.sha256(body).digest()
    with tempfile.NamedTemporaryFile() as file:
        file.write(message)
        file.flush()
        signature = subprocess.run(["openssl", "pkeyutl", "-sign",
                                    "-rawin", "-inkey", key,
                                    "-in", file.name],
                                   check=True, capture_output=True).stdout
    if len(signature) != 64:
        raise ValueError("not an Ed25519 key")
    header = (fixed[:3] + bytes([FEXTRA]) + fixed[4:] +
              (4 + 64).to_bytes(2, "little") + b"XS" +
              (64).to_bytes(2, "little") + signature)
    return header + body


def main(argv):
    if len(argv) == 3 and argv[1] == "--public-key":
        print(public_key(argv[2]).hex())
    elif len(argv) == 4:
        data = Path(argv[2]).read_bytes()
        Path(argv[3]).write_bytes(sign(argv[1], data))
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main(sys.argv)
