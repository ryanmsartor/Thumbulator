#!/usr/bin/env python3

# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import hashlib
import re
import sys
import zipfile
from pathlib import Path


def sha256(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def package_sources(source, source_url):
    """Rebase repository links from docs/ to the ZIP's flat licenses/ directory."""
    def rebase(match):
        target = match.group(1)
        if target.startswith("licenses/"):
            target = target.removeprefix("licenses/")
        elif target == "../LICENSE.md":
            target = "LICENSE.md"
        elif target.startswith("../"):
            target = source_url + "/" + target[3:]
        elif target.endswith(".md") and "/" not in target:
            target = source_url + "/docs/" + target
        return f"]({target})"

    return re.sub(r"\]\(([^)]+)\)", rebase, source.read_text(encoding="utf-8")).encode("utf-8")


def add_file(archive, source, archive_name, data=None):
    info = zipfile.ZipInfo(archive_name)
    info.date_time = (1980, 1, 1, 0, 0, 0)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.external_attr = (source.stat().st_mode & 0xFFFF) << 16
    archive.writestr(info, source.read_bytes() if data is None else data)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    parser.add_argument("--core-name", default="thumbulator")
    parser.add_argument("--core-armhf", required=True)
    parser.add_argument("--core-arm64", required=True)
    parser.add_argument("--info", required=True)
    parser.add_argument("--license", required=True)
    parser.add_argument("--sources", required=True)
    parser.add_argument("--source-url", default="https://github.com/ryanmsartor/Thumbulator/blob/main",
                        help="Repository file URL prefix for the packaged source inventory")
    parser.add_argument("--licenses-dir", required=True)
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
    ]
    for path, label in required:
        if not path.is_file():
            print(f"{label} missing: {path}", file=sys.stderr)
            return 1

    licenses_dir = Path(args.licenses_dir)
    if not licenses_dir.is_dir():
        print("license document directory missing: " + str(licenses_dir), file=sys.stderr)
        return 1
    license_documents = sorted(
        (path for path in licenses_dir.rglob("*") if path.is_file()),
        key=lambda path: path.relative_to(licenses_dir).as_posix(),
    )
    if not license_documents:
        print("license document directory is empty: " + str(licenses_dir), file=sys.stderr)
        return 1

    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    if output.exists():
        output.unlink()

    entries = [
        (Path(args.core_armhf), f"cores/{args.core_name}_libretro.so"),
        (Path(args.core_arm64), f"cores64/{args.core_name}_libretro.so"),
        (Path(args.info), f"info/{args.core_name}_libretro.info"),
        (Path(args.license), "licenses/LICENSE.md"),
        (Path(args.sources), "licenses/SOURCES.md"),
    ]
    entries.extend(
        (path, "licenses/" + path.relative_to(licenses_dir).as_posix())
        for path in license_documents
    )
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED) as archive:
        for source, archive_name in entries:
            data = package_sources(source, args.source_url.rstrip("/")) if archive_name == "licenses/SOURCES.md" else None
            add_file(archive, source, archive_name, data)

    checksum = sha256(output)
    print(checksum)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
