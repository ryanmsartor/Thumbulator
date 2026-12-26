#!/usr/bin/env python3

# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

"""Create a source bundle for the Tetracheilostoma release binaries."""

import argparse
import io
import subprocess
import sys
import tarfile
from pathlib import Path


def git(root, *args):
    return subprocess.run(
        ["git", "-C", str(root), *args],
        check=True,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    ).stdout.strip()


def gitlink_revision(root, revision, path):
    entry = git(root, "ls-tree", revision, path)
    fields = entry.split()
    if len(fields) != 4 or fields[0] != "160000" or fields[1] != "commit":
        raise ValueError(f"{path} is not a submodule in {revision}")
    return fields[2]


def add_archive(output, archive_bytes, prefix):
    with tarfile.open(fileobj=io.BytesIO(archive_bytes), mode="r:") as archive:
        for member in archive:
            member.name = f"{prefix}/{member.name}"
            output.addfile(member, archive.extractfile(member) if member.isfile() else None)


def add_file(output, source, archive_name):
    info = output.gettarinfo(str(source), archive_name)
    with source.open("rb") as stream:
        output.addfile(info, stream)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    parser.add_argument("--revision", required=True)
    parser.add_argument("--repository", default=".")
    args = parser.parse_args()

    root = Path(args.repository).resolve()
    micropython = root / "deps/micropython"
    editor = root / "deps/thumby-code-editor"
    project_revision = args.revision
    try:
        micro_revision = gitlink_revision(root, project_revision, "deps/micropython")
        editor_revision = gitlink_revision(root, project_revision, "deps/thumby-code-editor")
        if git(micropython, "rev-parse", "HEAD") != micro_revision:
            raise ValueError("checked-out MicroPython does not match the project gitlink")
        if git(editor, "rev-parse", "HEAD") != editor_revision:
            raise ValueError("checked-out Code Editor does not match the project gitlink")

        sprite = editor / "CoreThumbyFiles/lib/thumbySprite.py"
        editor_license = editor / "LICENSE"
        if not sprite.is_file() or not editor_license.is_file():
            raise ValueError("required Code Editor sprite source or GPL license is missing")

        output = Path(args.output)
        output.parent.mkdir(parents=True, exist_ok=True)
        prefix = "tetracheilostoma-source"
        manifest = (
            "Tetracheilostoma Corresponding Source bundle\n"
            f"Project revision: {project_revision}\n"
            f"MicroPython submodule revision: {micro_revision}\n"
            f"Thumby Code Editor submodule revision: {editor_revision}\n"
            "The Code Editor submodule is represented by the source file used by the build and its license.\n"
            "Optional nested MicroPython submodules are omitted; this Unix build disables their dependent features.\n"
            "Build configuration and instructions are in CMakeLists.txt and README.md.\n"
        )
        with tarfile.open(output, "w:gz") as archive:
            project_archive = subprocess.run(
                ["git", "-C", str(root), "archive", "--format=tar", project_revision],
                check=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
            ).stdout
            add_archive(archive, project_archive, prefix)
            micro_archive = subprocess.run(
                ["git", "-C", str(micropython), "archive", "--format=tar", micro_revision],
                check=True,
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
            ).stdout
            add_archive(archive, micro_archive, f"{prefix}/deps/micropython")
            add_file(archive, sprite, f"{prefix}/deps/thumby-code-editor/CoreThumbyFiles/lib/thumbySprite.py")
            add_file(archive, editor_license, f"{prefix}/deps/thumby-code-editor/LICENSE")
            info = tarfile.TarInfo(f"{prefix}/SOURCE-MANIFEST.txt")
            data = manifest.encode("utf-8")
            info.size = len(data)
            info.mode = 0o644
            archive.addfile(info, io.BytesIO(data))
    except (OSError, subprocess.CalledProcessError, ValueError) as error:
        detail = error.stderr.strip() if isinstance(error, subprocess.CalledProcessError) and error.stderr else str(error)
        print(f"source bundle failed: {detail}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
