# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Check the chime scene order, captions and recorded tones."""

from array import array
import math
from pathlib import Path
import unittest
from unittest.mock import patch

import check


def recording(tones):
    samples = array("h", [0]) * (18 * check.RATE * 2)
    for second, pitch, milliseconds in tones:
        first = round(second * check.RATE) * 2
        for frame in range(round(milliseconds * check.RATE / 1000)):
            value = round(8000 * math.sin(math.tau * pitch * frame / check.RATE))
            samples[first + 2 * frame] = samples[first + 2 * frame + 1] = value
    return samples


TONES = ((5.3, 880, 200), (9.3, 550, 120), (9.45, 1100, 160), (9.71, 660, 200))


class ChimeScene(unittest.TestCase):
    def test_manual_ownership_command_is_rejected(self):
        frames = (
            "QNX# chown 51700:51700 /dev/snd/pcmC0D0p /dev/chime "
            "51700 51700 /dev/snd/pcmC0D0p chimed 40f "
            "The warning chime service starts at boot.",
            "printf 'ding' > /dev/chime A write to the chime device plays a ding.",
            "chime seatbelt chime warn The warning cuts in while the seatbelt chime plays.",
            "playback opens refused for another user Another user cannot open playback directly.",
        )
        with patch.object(check, "extract_frame"), patch.object(check, "read_frame", side_effect=frames):
            with self.assertRaisesRegex(ValueError, "Manual ownership command on screen"):
                check.check_chime_words(None, Path("."))

    def test_chime_follows_recovery_with_four_caption_blocks(self):
        stems = list(check.CLIPS)
        self.assertEqual(stems[stems.index("04-recovery") + 1:stems.index("05-speech")],
                         ["07-chime"])
        durations = dict.fromkeys(stems, 10)
        durations["07-chime"] = 18
        section = check.captions(durations).split("00:00:40,000 --> ")[1]
        section = section.split("00:00:58,000 --> ")[0]
        self.assertEqual(section.count(" --> "), 3)

    def test_expected_tones(self):
        check.check_chime_sound(recording(TONES))

    def test_short_encoding_artifact_does_not_count_as_a_tone(self):
        tones = (*TONES[:3], (9.70, 550, 5), TONES[3])
        with self.assertRaisesRegex(ValueError, "Expected 4 chime tones"):
            check.check_chime_sound(recording(tones))
        check.check_chime_sound(recording(tones), compressed=True)

    def test_complete_seatbelt_tone_is_rejected(self):
        tones = (TONES[0], (9.3, 550, 200), (9.54, 1100, 160), (9.80, 660, 200))
        with self.assertRaisesRegex(ValueError, "shortened seatbelt tone"):
            check.check_chime_sound(recording(tones))

    def test_wrong_pitch_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "expected 880 Hz"):
            check.check_chime_sound(recording(((5.3, 660, 200), *TONES[1:])))

    def test_missing_warning_is_rejected(self):
        with self.assertRaisesRegex(ValueError, "Expected 4 chime tones"):
            check.check_chime_sound(recording(TONES[:-1]))
