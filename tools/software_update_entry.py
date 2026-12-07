#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright The XCSoar Project

"""Print the "software-update" repository entry for a release package.

The size and the SHA-256 are read from the file; everything else is
given.  Refuses what XCSoar would ignore or refuse, so a typo cannot
publish an entry every installation ignores.  See doc/release.rst.
"""

import argparse
import hashlib
import os
import re
import sys
from urllib.parse import urlparse

# MAX_SOFTWARE_PACKAGE_SIZE in src/Repository/FileRepository.hpp
MAX_PACKAGE_SIZE = 512 * 1024 * 1024
# a part of VersionNumber is a 32-bit unsigned in XCSoar
MAX_VERSION_PART = 2**32 - 1
APPIMAGE_ARCHITECTURES = ("x86_64", "aarch64", "armhf")


def make_entry(path, target, version, package_url, architecture=None,
               uri="https://xcsoar.org/download/", channel="stable"):
    if not re.fullmatch(r"[0-9]+\.[0-9]+(\.[0-9]+)?", version) or \
       any(int(part) > MAX_VERSION_PART for part in version.split(".")):
        raise ValueError(f"malformed version: {version}")

    name = os.path.basename(path)
    url = urlparse(package_url)
    # XCSoar accepts only these exact, lower-case prefixes; urlparse()
    # would lower-case the scheme
    if not package_url.startswith(("http://", "https://")) or \
       os.path.basename(url.path) != name:
        raise ValueError(f"{package_url} is not an http(s) URL of {name}")

    if target == "UNIX":
        # the AppImage installs only from an entry naming its CPU
        if architecture not in APPIMAGE_ARCHITECTURES:
            raise ValueError("an AppImage needs --architecture")
        if name != f"XCSoar-{version}-{architecture}.AppImage":
            raise ValueError(f"{name} is not XCSoar {version} "
                             f"for {architecture}")

    size = os.path.getsize(path)
    if size == 0 or size > MAX_PACKAGE_SIZE:
        raise ValueError(f"{name} has {size} bytes")

    sha256 = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            sha256.update(chunk)

    entry_name = f"xcsoar-{target}" + \
        (f"-{architecture}" if architecture else "")
    lines = [f"name = {entry_name}",
             f"uri = {uri}",
             "type = software-update",
             f"target = {target}",
             f"version = {version}",
             f"channel = {channel}"]
    if architecture:
        lines.append(f"architecture = {architecture}")
    lines += [f"package = {package_url}",
              f"package-size = {size}",
              f"sha256 = {sha256.hexdigest()}"]
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--target", required=True,
                        choices=("UNIX", "KOBO", "ANDROID"))
    parser.add_argument("--version", required=True)
    parser.add_argument("--architecture")
    parser.add_argument("--package-url", required=True)
    parser.add_argument("package")
    args = parser.parse_args()

    try:
        sys.stdout.write(make_entry(args.package, args.target, args.version,
                                    args.package_url, args.architecture))
    except (OSError, ValueError) as e:
        sys.exit(f"{sys.argv[0]}: {e}")


if __name__ == "__main__":
    main()
