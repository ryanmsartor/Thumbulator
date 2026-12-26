#!/usr/bin/env python3

# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

import hashlib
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
            third_party_notices = temp / "THIRD_PARTY_NOTICES.txt"
            armhf.write_bytes(b"\x7fELF-armhf")
            arm64.write_bytes(b"\x7fELF-arm64")
            info.write_text("core=test\n")
            license_file.write_text("GPL-3.0-or-later\n")
            sources.write_text("sources\n")
            third_party_notices.write_text("third-party notices\n")
            archive = temp / "thumbulator.zip"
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
                    "--third-party-notices", str(third_party_notices),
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
                self.assertIn("LICENSE.md", names)
                self.assertIn("SOURCES.md", names)
                self.assertIn("licenses/THIRD_PARTY_NOTICES.txt", names)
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
            license_file = temp / "LICENSE.md"
            sources = temp / "SOURCES.md"
            third_party_notices = temp / "THIRD_PARTY_NOTICES.txt"
            armhf.write_bytes(b"\x7fELF-armhf")
            arm64.write_bytes(b"\x7fELF-arm64")
            info.write_text("core=test\n")
            license_file.write_text("GPL-3.0-or-later\n")
            sources.write_text("sources\n")
            third_party_notices.write_text("third-party notices\n")
            archive = temp / "tetracheilostoma.zip"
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
                    "--third-party-notices", str(third_party_notices),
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


if __name__ == "__main__":
    unittest.main()
