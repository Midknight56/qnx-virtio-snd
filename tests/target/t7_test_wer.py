import unittest

from t7_wer import word_error_rate


class WordErrorRateTest(unittest.TestCase):
    reference = "one two three four five six seven eight nine ten"

    def test_exact_match_ignores_case_and_punctuation(self):
        self.assertEqual(word_error_rate(self.reference, self.reference.upper() + "."), 0)

    def test_one_wrong_word_in_ten(self):
        transcript = "one two three four five six seven eight nine red"
        self.assertEqual(word_error_rate(self.reference, transcript), 0.1)

    def test_empty_transcript(self):
        self.assertEqual(word_error_rate(self.reference, ""), 1)

    def test_inserted_and_missing_words(self):
        self.assertEqual(word_error_rate(self.reference, "extra " + self.reference), 0.1)
        self.assertEqual(word_error_rate(self.reference, self.reference.removeprefix("one ")), 0.1)

    def test_empty_reference(self):
        with self.assertRaises(ValueError):
            word_error_rate("  . ", "any words")


if __name__ == "__main__":
    unittest.main(verbosity=2)
