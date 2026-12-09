#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Summarize local HSFZ framing without printing addressing or payload data."""

import argparse
import json
import os
import stat
import sys

MAX_INPUT = 1024 * 1024
MAX_FRAME_BODY = 65536


def summarize(data):
    """Accept complete reassembled frames; return only aggregate categories."""
    if len(data) > MAX_INPUT:
        raise ValueError("input exceeds local analysis limit")
    counts = {"frames": 0, "diagnostic": 0, "acknowledgement": 0, "other": 0}
    offset = 0
    while offset < len(data):
        if len(data) - offset < 6:
            raise ValueError("incomplete frame header")
        length = int.from_bytes(data[offset:offset + 4], "big")
        control = int.from_bytes(data[offset + 4:offset + 6], "big")
        if length > MAX_FRAME_BODY:
            raise ValueError("frame exceeds local analysis limit")
        end = offset + 6 + length
        if end > len(data):
            raise ValueError("incomplete frame body")
        if control in (1, 2) and length < 2:
            raise ValueError("addressed frame lacks address fields")
        category = "diagnostic" if control == 1 else "acknowledgement" if control == 2 else "other"
        counts["frames"] += 1
        counts[category] += 1
        offset = end
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stream", help="local regular file containing reassembled HSFZ bytes (not PCAP)")
    args = parser.parse_args()
    try:
        if not stat.S_ISREG(os.lstat(args.stream).st_mode):
            raise ValueError("input must be a regular file")
        # Linux-only flags prevent following symlinks or blocking on a FIFO.
        descriptor = os.open(args.stream, os.O_RDONLY | os.O_NONBLOCK | os.O_NOFOLLOW)
        with os.fdopen(descriptor, "rb") as source:
            if not stat.S_ISREG(os.fstat(source.fileno()).st_mode):
                raise ValueError("input must be a regular file")
            data = source.read(MAX_INPUT + 1)
        result = summarize(data)
    except OSError:
        print("Cannot read input file.", file=sys.stderr)
        return 2
    except ValueError as error:
        print(str(error), file=sys.stderr)
        return 2
    print(json.dumps(result, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
