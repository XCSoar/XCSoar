#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright The XCSoar Project

"""Serve release packages and a repository index announcing them.

For testing the software update on a PC, a Kobo or an Android device
in the same network: add the printed URL under Config > Site Files >
User repositories.  See doc/test_debug_utilities.rst.
"""

import argparse
import functools
import http.server
import os
import re
import socket
import tempfile
import time

from software_update_entry import make_entry


def package_target(name):
    """The target and architecture of a package, from its file name."""
    m = re.fullmatch(r"XCSoar-.*-(x86_64|aarch64|armhf)\.AppImage", name)
    if m:
        return "UNIX", m.group(1)
    if name.endswith(".tgz"):
        return "KOBO", None
    if name.endswith(".apk"):
        return "ANDROID", None
    raise ValueError(f"unknown package type: {name}")


def write_repository(directory, packages, version, base_url):
    """Link the packages into @directory and write its "repository"."""
    with open(os.path.join(directory, "repository"), "w") as f:
        for path in packages:
            name = os.path.basename(path)
            os.symlink(os.path.abspath(path), os.path.join(directory, name))
            target, architecture = package_target(name)
            f.write(make_entry(path, target, version, base_url + name,
                               architecture,
                               uri=base_url) + "\n")


class Handler(http.server.SimpleHTTPRequestHandler):
    rate = 0  # bytes per second; 0 means no limit

    def copyfile(self, source, outputfile):
        """Pace downloads with --rate, to test cancelling them."""
        if not self.rate:
            return super().copyfile(source, outputfile)
        while chunk := source.read(max(self.rate // 4, 1)):
            outputfile.write(chunk)
            time.sleep(0.25)


def local_address():
    """The address other devices reach this computer at; sends nothing."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.connect(("192.0.2.1", 9))
        return s.getsockname()[0]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--version", required=True,
                        help="the version the packages contain")
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--host", help="the address devices connect to")
    parser.add_argument("--rate", type=int, default=0, metavar="KIB",
                        help="limit downloads to KIB KiB/s, to test "
                             "cancelling them")
    parser.add_argument("package", nargs="+",
                        help="XCSoar-VERSION-ARCH.AppImage, *.tgz, *.apk")
    args = parser.parse_args()
    if args.rate < 0:
        parser.error("--rate must not be negative")
    # the index names the port, so it must be known before binding
    if not 0 < args.port < 65536:
        parser.error("--port must be 1 to 65535")

    Handler.rate = args.rate * 1024
    base_url = f"http://{args.host or local_address()}:{args.port}/"
    with tempfile.TemporaryDirectory() as directory:
        try:
            write_repository(directory, args.package, args.version, base_url)
        except (OSError, ValueError) as e:
            parser.error(str(e))

        print(open(os.path.join(directory, "repository")).read(), end="")
        print(f"User repository: {base_url}repository")
        handler = functools.partial(Handler, directory=directory)
        with http.server.ThreadingHTTPServer(("", args.port),
                                             handler) as server:
            try:
                server.serve_forever()
            except KeyboardInterrupt:
                pass


if __name__ == "__main__":
    main()
