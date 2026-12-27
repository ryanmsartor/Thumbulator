#!/usr/bin/env python3

# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

import hashlib
import posixpath
import re
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path


class PackageReleaseTests(unittest.TestCase):
    def test_package_layout(self):
        root = Path(__file__).resolve().parents[2]
        script = root / "tools" / "package-release.py"
        with tempfile.TemporaryDirectory() as directory:
            temp = Path(directory)
            armhf = temp / "thumbulator-libretro-armhf.so"
            arm64 = temp / "thumbulator-libretro-arm64.so"
            info = temp / "thumbulator-libretro.info"
            license_file = temp / "LICENSE.md"
            sources = temp / "SOURCES.md"
            licenses_dir = temp / "licenses"
            licenses_dir.mkdir()
            third_party_notices = licenses_dir / "THIRD_PARTY_NOTICES.txt"
            tomthumb_license = licenses_dir / "TOMTHUMB-BSD-3-Clause.txt"
            armhf.write_bytes(b"\x7fELF-armhf")
            arm64.write_bytes(b"\x7fELF-arm64")
            info.write_text("core=test\n")
            license_file.write_text("GPL-3.0-or-later\n")
            sources.write_text("sources\n")
            third_party_notices.write_text("third-party notices\n")
            tomthumb_license.write_text("TomThumb license\n")
            archive = temp / "thumbulator_libretro.zip"
            result = subprocess.run(
                [
                    sys.executable,
                    str(script),
                    "--output", str(archive),
                    "--core-armhf", str(armhf),
                    "--core-arm64", str(arm64),
                    "--info", str(info),
                    "--license", str(license_file),
                    "--sources", str(sources),
                    "--licenses-dir", str(licenses_dir),
                ],
                check=True,
                capture_output=True,
                text=True,
            )
            self.assertEqual(len(result.stdout.strip()), 64)
            with zipfile.ZipFile(archive) as package:
                names = set(package.namelist())
                self.assertIn("cores/thumbulator_libretro.so", names)
                self.assertIn("cores64/thumbulator_libretro.so", names)
                self.assertIn("info/thumbulator_libretro.info", names)
                self.assertIn("licenses/LICENSE.md", names)
                self.assertIn("licenses/SOURCES.md", names)
                self.assertIn("licenses/THIRD_PARTY_NOTICES.txt", names)
                self.assertIn("licenses/TOMTHUMB-BSD-3-Clause.txt", names)
            digest = hashlib.sha256(archive.read_bytes()).hexdigest()
            self.assertEqual(len(digest), 64)

    def test_tetracheilostoma_package_layout(self):
        root = Path(__file__).resolve().parents[2]
        script = root / "tools" / "package-release.py"
        with tempfile.TemporaryDirectory() as directory:
            temp = Path(directory)
            armhf = temp / "tetracheilostoma-libretro-armhf.so"
            arm64 = temp / "tetracheilostoma-libretro-arm64.so"
            info = temp / "tetracheilostoma-libretro.info"
            license_file = root / "LICENSE.md"
            sources = root / "docs" / "SOURCES.md"
            licenses_dir = root / "docs" / "licenses"
            source_url = "https://example.org/project/blob/revision"
            armhf.write_bytes(b"\x7fELF-armhf")
            arm64.write_bytes(b"\x7fELF-arm64")
            info.write_text("core=test\n")
            archive = temp / "tetracheilostoma_libretro.zip"
            subprocess.run(
                [
                    sys.executable,
                    str(script),
                    "--output", str(archive),
                    "--core-name", "tetracheilostoma",
                    "--core-armhf", str(armhf),
                    "--core-arm64", str(arm64),
                    "--info", str(info),
                    "--license", str(license_file),
                    "--sources", str(sources),
                    "--source-url", source_url,
                    "--licenses-dir", str(licenses_dir),
                ],
                check=True,
                capture_output=True,
                text=True,
            )
            with zipfile.ZipFile(archive) as package:
                names = set(package.namelist())
                self.assertIn("cores/tetracheilostoma_libretro.so", names)
                self.assertIn("cores64/tetracheilostoma_libretro.so", names)
                self.assertIn("info/tetracheilostoma_libretro.info", names)
                self.assertIn("licenses/LICENSE.md", names)
                self.assertIn("licenses/SOURCES.md", names)
                self.assertIn("licenses/THIRD_PARTY_NOTICES.txt", names)
                inventory = package.read("licenses/SOURCES.md").decode("utf-8")
                targets = re.findall(r"\]\(([^)]+)\)", inventory)
                self.assertIn(source_url + "/docs/IMPLEMENTATION.md", targets)
                self.assertIn(source_url + "/src/shared/libretro/libretro.h", targets)
                for target in targets:
                    if target.startswith("https://"):
                        continue
                    path = posixpath.normpath("licenses/" + target.split("#")[0])
                    self.assertIn(path, names, target)


if __name__ == "__main__":
    unittest.main()
