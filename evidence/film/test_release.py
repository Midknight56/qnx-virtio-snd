"""Check the public opening, captions and full test table."""

from pathlib import Path
import re
import unittest

import capture
import check
from test_chime import recording


ROOT = Path(__file__).resolve().parents[2]


class FilmRelease(unittest.TestCase):
    def test_opening_starts_with_the_car_warning(self):
        durations = dict.fromkeys(getattr(check, "FILM_ORDER", check.CLIPS), 10)
        durations[check.CHIME_STEM] = 18
        first = check.captions(durations).split("\n\n", 1)[0]
        self.assertIn("00:00:00,000 --> 00:00:10,000", first)
        self.assertIn("A car warning cuts in while other sound plays.", first)

    def test_public_captions_have_no_test_codes(self):
        durations = dict.fromkeys(check.CLIPS, 10)
        durations[check.CHIME_STEM] = 18
        self.assertIsNone(re.search(r"\bT\d+\b", check.captions(durations)))

    def test_final_table_includes_all_eleven_results(self):
        rows = capture.gate_rows(ROOT / "evidence" / "gate-1a2f4a0.md")
        self.assertEqual(len(rows), 11)
        self.assertEqual([name for name, _, _ in rows[-3:]], ["T8", "T10", "T11"])

    def test_draft_points_to_the_eleven_row_run(self):
        draft = (ROOT / "docs" / "devpost" / "DRAFT.md").read_text(encoding="utf-8")
        self.assertIn("[Full test run](../../evidence/gate-1a2f4a0.md)", draft)

    def test_one_window_across_the_warning_transition_is_not_a_tone(self):
        samples = recording(((5.3, 880, 200), (9.29, 550, 128),
                             (9.418, 1100, 160), (9.68, 660, 200)))
        check.check_chime_sound(samples)

    def test_warning_must_sound_during_the_opening_line(self):
        samples = recording(((5.3, 880, 200), (9.9, 550, 130),
                             (10.04, 1100, 160), (10.3, 660, 200)))
        with self.assertRaisesRegex(ValueError, "warning starts after the opening line"):
            check.check_chime_sound(samples)
