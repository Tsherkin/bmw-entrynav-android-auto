#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check Android Auto version negotiation only, stopping before TLS."""

import argparse
import os
import socket
import struct
import subprocess
import sys
import time

REQUEST = bytes.fromhex("00 03 00 06 00 01 00 01 00 01")
REMOTE = "tcp:5277"
TIMEOUT = 5


class CheckError(Exception):
    pass


def adb(executable, *args):
    # Never echo command lines, device listings or adb errors containing serials.
    try:
        result = subprocess.run([executable, *args], capture_output=True,
                                stdin=subprocess.DEVNULL, timeout=TIMEOUT)
    except subprocess.TimeoutExpired:
        raise CheckError("adb timed out") from None
    except OSError:
        raise CheckError("Could not run adb. Check --adb") from None
    if result.returncode:
        raise CheckError("adb command failed")
    return result.stdout.decode(errors="replace").strip()


def select_device(listing, selected):
    rows = [line.split() for line in listing.splitlines()
            if line.strip() and not line.startswith("List of devices attached")]
    if selected:
        rows = [row for row in rows if row[0] == selected]
    if len(rows) != 1:
        raise CheckError("Connect exactly one device or set ANDROID_SERIAL")
    if rows[0][1:2] != ["device"]:
        raise CheckError("Selected device is offline or unauthorized")
    return rows[0][0]


def exchange(conn):
    deadline = time.monotonic() + TIMEOUT

    def read_exact(size):
        buf = bytearray()
        while len(buf) < size:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError
            conn.settimeout(remaining)
            part = conn.recv(size - len(buf))
            if not part:
                raise CheckError("Connection closed before the version reply completed")
            buf.extend(part)
        return buf

    conn.sendall(REQUEST)
    # One complete, plaintext control frame carrying the version response.
    if read_exact(4) != bytes.fromhex("00 03 00 08"):
        raise CheckError("Unexpected version frame header or length")
    message, major, minor, status = struct.unpack(">4H", read_exact(8))
    if message != 2:
        raise CheckError("Expected a version response")
    return major, minor, status


def probe(executable):
    device = select_device(adb(executable, "devices"), os.getenv("ANDROID_SERIAL"))

    def forward(*args):
        return adb(executable, "-s", device, "forward", *args)

    value = forward("--no-rebind", "tcp:0", REMOTE)
    if not (value.isascii() and value.isdigit() and len(value) <= 5 and 0 < int(value) <= 65535):
        raise CheckError("adb returned no valid local port. Check adb forward --list")
    local = f"tcp:{int(value)}"
    try:
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as conn:
            conn.settimeout(TIMEOUT)
            conn.connect(("127.0.0.1", int(value)))
            return exchange(conn)
    finally:
        try:
            rows = [line.split() for line in forward("--list").splitlines()]
            if [device, local, REMOTE] in rows:
                forward("--remove", local)
        except CheckError:
            raise CheckError(f"Could not verify or remove {local}. Check adb forward --list") from None


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--adb", default="adb", help="adb or local wrapper executable")
    args = parser.parse_args(argv)
    try:
        major, minor, status = probe(args.adb)
    except (CheckError, OSError) as exc:
        reason = str(exc) if isinstance(exc, CheckError) else "Local connection failed or timed out"
        print(f"Version check failed. {reason}", file=sys.stderr)
        return 1
    supported = status == 0 and major == 1 and minor in (1, 7)
    print(f"Android Auto version reply {major}.{minor}, status {status}, "
          f"supported by receiver {'yes' if supported else 'no'}. Stopped before TLS.")
    return 0 if supported else 1


if __name__ == "__main__":
    sys.exit(main())
