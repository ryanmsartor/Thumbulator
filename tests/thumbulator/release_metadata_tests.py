#!/usr/bin/env python3

# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

import re
import sys
import unittest
from pathlib import Path


INFO_PATH = Path(sys.argv[1]) if len(sys.argv) > 1 else None


class ReleaseMetadataTests(unittest.TestCase):
    def test_version_and_libretro_metadata(self):
        root = Path(__file__).resolve().parents[2]
        version = (root / "thumbulator_version.txt").read_text().strip()
        self.assertRegex(version, r"^[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?$")
        info_path = INFO_PATH or (root / "thumbulator_libretro.info")
        info = info_path.read_text()
        self.assertIn(f'display_version = "{version}"', info)
        self.assertIn('savestate = "true"', info)
        self.assertIn('license = "GPLv3+"', info)
        self.assertTrue((root / "LICENSE.md").is_file())
        self.assertTrue((root / "docs" / "SOURCES.md").is_file())
        self.assertTrue((root / "docs" / "licenses" / "THIRD_PARTY_NOTICES.txt").is_file())
        notices = (root / "docs" / "licenses" / "THIRD_PARTY_NOTICES.txt").read_text()
        self.assertIn("LittleFS", notices)
        self.assertIn("libretro.h", notices)
        self.assertIn("BSD-3-Clause", notices)
        self.assertIn("MIT", notices)

        tetracheilostoma_version = (
            root / "tetracheilostoma_version.txt"
        ).read_text().strip()
        self.assertRegex(
            tetracheilostoma_version,
            r"^[0-9]+\.[0-9]+\.[0-9]+(?:-[0-9A-Za-z.-]+)?$",
        )
        tetracheilostoma_template = (
            root / "tetracheilostoma_libretro.info.in"
        ).read_text()
        self.assertIn(
            'display_version = "@TETRACHEILOSTOMA_VERSION_FULL@"',
            tetracheilostoma_template,
        )


if __name__ == "__main__":
    sys.argv = sys.argv[:1]
    unittest.main()
