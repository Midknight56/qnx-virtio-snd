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


class Mixer(unittest.TestCase):
    def test_readings_come_only_from_what_the_guest_printed(self):
        from render import Readings
        readings = Readings()
        self.assertEqual(readings.snapshot(), {"clients": None, "rate": None, "volume": None, "switch": None})
        readings.feed("vsnd-info 0.1 playback device=0 clients=2 slots=64\r\n"
                      "vsnd-info 0.1 counters submitted=403 device_rate=48000 period_bytes=6144\r\n"
                      "numid=3,iface=MIXER,name='PCM Mixer Playback Volume'\r\n"
                      "  ; type=INTEGER,access=rw---R--,values=2,min=0,max=600,step=1\r\n"
                      "  : values=480,480\r\n")
        self.assertEqual(readings.snapshot(), {"clients": 2, "rate": 48000, "volume": (480, 480, 600),
                                               "switch": None})
        readings.feed("QNX# amixer -c 0 cset \"name=PCM Mixer Playback Switch\" off\r\n")
        self.assertEqual(readings.snapshot()["switch"], "off")
        readings.feed("QNX# amixer -q -c 0 cset \"name=PCM Mixer Playback Switch\" on\r\n")
        self.assertEqual(readings.snapshot()["switch"], "on")

    def test_levels_are_measured_from_the_film_sound(self):
        import array
        from render import frame_levels
        step = check.RATE // check.FPS
        loud = array.array("h", [16384, -16384] * step)
        quiet = array.array("h", [3, 3] * step)
        left, right = frame_levels(loud + quiet)[0]
        self.assertAlmostEqual(left, -6.02, places=1)
        self.assertEqual(frame_levels(loud + quiet)[1], (None, None))

    def test_meter_falls_back_slowly_and_holds_the_peak(self):
        from render import FLOOR_DB, Meter, RELEASE_DB
        meter = Meter()
        shown, hold, active = meter.update((-6.0, -6.0))
        self.assertEqual((shown[0], hold[0], active), (-6.0, -6.0, True))
        shown, hold, active = meter.update((None, None))
        self.assertEqual((shown[0], hold[0], active), (-6.0 - RELEASE_DB, -6.0, False))
        self.assertGreater(shown[0], FLOOR_DB)
