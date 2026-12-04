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


class CutCues(unittest.TestCase):
    def test_cue_at_a_section_start_stays_in_its_clip(self):
        import array
        import capture
        sections = {"01-tone": [0, 10], "02-record": [10.15, 18.15], "03-mix": [18.47, 27.149268],
                    "04-recovery": [27.149268, 50.22440439], "05-speech": [50.22440439, 62.17]}
        cues = {"opening": 1.01, "mix": 18.48, "quiet": 20.8, "mute": 22.8,
                "player_before_kill": 27.14927, "after_kill": 29.3, "after_restart": 36.4,
                "after_reset": 43.6, "speech": 50.22443917, "readback": 55.0}
        marks = {"audio_at_prompt": 0, "sections": sections, "cues": cues}
        source = array.array("h", bytes(65 * check.RATE * 2 * 2))
        timeline = capture.cut(source, marks)[0]
        start, starts = 0, {}
        for stem, seconds in timeline["durations"].items():
            starts[stem] = start
            start += seconds
        for name, stem in check.CUE_CLIPS.items():
            when = timeline["cues"][name]
            self.assertTrue(starts[stem] <= when < starts[stem] + timeline["durations"][stem], name)
