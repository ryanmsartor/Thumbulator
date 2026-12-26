#!/usr/bin/env python3

# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later

import re
import unittest
from pathlib import Path


class ReleaseMetadataTests(unittest.TestCase):
    def test_version_and_libretro_metadata(self):
        root = Path(__file__).resolve().parents[2]
        version = (root / "version.txt").read_text().strip()
        self.assertRegex(version, r"^[0-9]+\.[0-9]+\.[0-9]+$")
        info = (root / "thumbulator_libretro.info").read_text()
        self.assertIn('display_version = "0.1.0-beta"', info)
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


if __name__ == "__main__":
    unittest.main()
