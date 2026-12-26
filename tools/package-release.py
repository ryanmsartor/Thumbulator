#!/usr/bin/env python3

# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import hashlib
import sys
import zipfile
from pathlib import Path


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def add_file(archive, source, archive_name):
    info = zipfile.ZipInfo(archive_name)
    info.date_time = (1980, 1, 1, 0, 0, 0)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = (source.stat().st_mode & 0xFFFF) << 16
    archive.writestr(info, source.read_bytes())


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    parser.add_argument("--core-name", default="thumbulator")
    parser.add_argument("--core-armhf", required=True)
    parser.add_argument("--core-arm64", required=True)
    parser.add_argument("--info", required=True)
    parser.add_argument("--license", required=True)
    parser.add_argument("--sources", required=True)
    parser.add_argument("--third-party-notices", required=True)
    args = parser.parse_args()

    if not args.core_name.replace("-", "").replace("_", "").isalnum():
        print("core name must contain only letters, digits, '-' or '_'", file=sys.stderr)
        return 1

    required = [
        (Path(args.core_armhf), "ARMHF core"),
        (Path(args.core_arm64), "ARM64 core"),
        (Path(args.info), "libretro info"),
        (Path(args.license), "license"),
        (Path(args.sources), "sources"),
        (Path(args.third_party_notices), "third-party notices"),
    ]
    for path, label in required:
        if not path.is_file():
            print(f"{label} missing: {path}", file=sys.stderr)
            return 1

    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    if output.exists():
        output.unlink()

    entries = [
        (Path(args.core_armhf), f"cores/{args.core_name}_libretro.so"),
        (Path(args.core_arm64), f"cores64/{args.core_name}_libretro.so"),
        (Path(args.info), f"info/{args.core_name}_libretro.info"),
        (Path(args.license), "LICENSE.md"),
        (Path(args.sources), "SOURCES.md"),
        (Path(args.third_party_notices), "licenses/THIRD_PARTY_NOTICES.txt"),
    ]
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for source, archive_name in entries:
            add_file(archive, source, archive_name)

    checksum = sha256(output)
    print(checksum)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
