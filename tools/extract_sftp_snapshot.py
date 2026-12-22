#!/usr/bin/env python3
"""Extract a verified DevilutionX SFTP generation to a NEW directory.

This is an offline recovery tool, not part of game synchronization.
"""
import argparse
import hashlib
from pathlib import Path
import re
import sys

HEADER = b"DVL-SFTP-SNAPSHOT-1\n"
MAX_FILE = 64 * 1024 * 1024
MAX_SNAPSHOT = 256 * 1024 * 1024
GENERATION = re.compile(r"snapshot-[0-9]{16}-([0-9a-f]{64})\Z")
SAVE_NAME = re.compile(
    rb"(?:(?:single|multi|spawn|share)_(?:[0-9]|[1-8][0-9]|9[0-8])|stash(?:_spawn)?)\.(?:sv|hsv)\Z"
)


def decode(source):
    match = GENERATION.fullmatch(source.name)
    if not match or source.stat().st_size > MAX_SNAPSHOT:
        raise ValueError("Invalid snapshot filename or size")
    with source.open("rb") as stream:
        data = stream.read(MAX_SNAPSHOT + 1)
    if len(data) > MAX_SNAPSHOT or hashlib.sha256(data).hexdigest() != match[1]:
        raise ValueError("Snapshot SHA-256 verification failed")
    if not data.startswith(HEADER):
        raise ValueError("Invalid snapshot header")
    offset = len(HEADER)
    files = {}
    while offset < len(data):
        newline = data.find(b"\n", offset)
        if newline < 0:
            raise ValueError("Truncated entry header")
        fields = data[offset:newline].split(b" ")
        if len(fields) != 3:
            raise ValueError("Invalid entry header")
        name, size, digest = fields
        if not SAVE_NAME.fullmatch(name) or not re.fullmatch(rb"[0-9]+", size):
            raise ValueError("Invalid save name or size")
        if not re.fullmatch(rb"[0-9a-f]{64}", digest):
            raise ValueError("Invalid file digest")
        length = int(size)
        offset = newline + 1
        if not 0 < length <= MAX_FILE or offset + length > len(data):
            raise ValueError("Truncated or oversized entry")
        payload = data[offset:offset + length]
        if hashlib.sha256(payload).hexdigest().encode("ascii") != digest:
            raise ValueError("Save file hash verification failed")
        filename = name.decode("ascii")
        if filename in files:
            raise ValueError("Duplicate save name")
        files[filename] = payload
        offset += length
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("snapshot", type=Path)
    parser.add_argument("new_directory", type=Path)
    args = parser.parse_args()
    try:
        files = decode(args.snapshot)
        # Never overwrite existing files or extract directly into a save directory.
        args.new_directory.mkdir(exist_ok=False)
        for name, payload in files.items():
            with (args.new_directory / name).open("xb") as stream:
                stream.write(payload)
    except (OSError, ValueError) as error:
        print(f"Recovery failed: {error}", file=sys.stderr)
        return 1
    print(f"Verified and extracted {len(files)} save files into {args.new_directory}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
