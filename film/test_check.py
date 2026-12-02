# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Check that real image text is accepted or rejected by the word check."""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from PIL import Image, ImageDraw, ImageFont

FONTS = Path(os.environ.get("VSND_FILM_FONTS", "/usr/share/fonts/truetype/dejavu"))


class WordCheck(unittest.TestCase):
    def check_frame(self, word):
        with tempfile.TemporaryDirectory() as temporary:
            frame = Path(temporary) / "frame.png"
            image = Image.new("RGB", (840, 220), "#0d171b")
            font = ImageFont.truetype(str(FONTS / "DejaVuSans-Bold.ttf"), 72)
            ImageDraw.Draw(image).text((50, 50), word, fill="#f5f2e9", font=font)
            image.save(frame)
            return subprocess.run(
                [sys.executable, "-B", str(Path(__file__).with_name("check.py")),
                 "--frame", str(frame)],
                capture_output=True, text=True, timeout=30,
            )

    def test_banned_word_in_one_frame(self):
        result = self.check_frame("FAKE")
        self.assertEqual((result.returncode, result.stderr.strip()),
                         (1, "FAIL Blocked word in frame.png"), result.stdout)

    def test_clean_frame(self):
        result = self.check_frame("GREEN")
        self.assertEqual((result.returncode, result.stdout.strip()),
                         (0, "PASS frame.png. No blocked words found."), result.stderr)


if __name__ == "__main__":
    unittest.main()
