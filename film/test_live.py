# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Checks for the captured film's sound and terminal."""

from pathlib import Path
import unittest
from unittest.mock import patch

import check
from render import Terminal


class LiveSound(unittest.TestCase):
    def test_opening_only_audio_is_rejected(self):
        second = b"\x00\x20" * 96000
        silent = bytes(len(second))
        opening = silent * 4 + second * 6
        joined = opening + silent * 50
        with patch.object(check, "media", side_effect=[joined, opening]):
            with self.assertRaisesRegex(ValueError, "audio after the opening"):
                check.check_audio(Path("joined.mp4"), Path("opening.mp4"))


class Replay(unittest.TestCase):
    def test_output_updates_the_screen_as_it_arrives(self):
        terminal = Terminal(5, 2)
        terminal.feed("first\r\nabc")
        terminal.feed("\rxy\bZ!\r\nlast!")
        self.assertEqual(["".join(row) for row in terminal.rows], ["xZ!  ", "last!"])

    def test_long_output_wraps_without_losing_characters(self):
        terminal = Terminal(5, 2)
        terminal.feed("1234567890")
        self.assertEqual(["".join(row) for row in terminal.rows], ["12345", "67890"])


if __name__ == "__main__":
    unittest.main()
