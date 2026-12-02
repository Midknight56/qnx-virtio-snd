import argparse
import re
from pathlib import Path


def words(text):
    text = text.casefold().replace("’", "'")
    return re.findall(r"[^\W_]+(?:'[^\W_]+)*", text)


def word_error_rate(reference, transcript):
    expected = words(reference)
    actual = words(transcript)
    if not expected:
        raise ValueError("reference has no words")

    previous = list(range(len(actual) + 1))
    for index, expected_word in enumerate(expected, start=1):
        current = [index]
        for column, actual_word in enumerate(actual, start=1):
            current.append(min(
                previous[column] + 1,
                current[-1] + 1,
                previous[column - 1] + (expected_word != actual_word),
            ))
        previous = current
    return previous[-1] / len(expected)


def main():
    parser = argparse.ArgumentParser(description="Check word error rate against a 10% limit.")
    parser.add_argument("reference", type=Path)
    parser.add_argument("transcript", type=Path)
    args = parser.parse_args()
    try:
        rate = word_error_rate(
            args.reference.read_text(encoding="utf-8"), args.transcript.read_text(encoding="utf-8")
        )
    except (OSError, ValueError) as error:
        parser.exit(2, f"WER: {error}\n")

    passed = rate <= 0.10
    result = "PASS" if passed else "FAIL"
    print(f"WER {rate:.2%} (limit 10%): {result}")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
