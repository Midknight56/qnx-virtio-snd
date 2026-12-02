"""Check both tones and the software controls in one host recording."""

import array
import math
import sys
import wave


def tone_level(samples, hz, rate):
    step = math.tau * hz / rate
    sine = sum(sample * math.sin(step * i) for i, sample in enumerate(samples))
    cosine = sum(sample * math.cos(step * i) for i, sample in enumerate(samples))
    return 2 * math.hypot(sine, cosine) / (len(samples) * 32768)


def check(path):
    with wave.open(path, "rb") as wav:
        rate = wav.getframerate()
        if (rate, wav.getnchannels(), wav.getsampwidth()) != (48000, 2, 2):
            raise ValueError("expected 48000 Hz stereo S16")
        if wav.getnframes() < 7 * rate:
            raise ValueError("recording is too short")
        block_size = rate // 4
        stages = ("both tones", "lower volume", "mute")
        stage = consecutive = 0
        for _ in range(wav.getnframes() // block_size):
            samples = array.array("h", wav.readframes(block_size))
            if sys.byteorder != "little":
                samples.byteswap()
            levels = [tone_level(samples[channel::2], hz, rate)
                      for channel in (0, 1) for hz in (440, 660)]
            matches = (
                all(0.27 < level < 0.45 for level in levels),
                all(0.06 < level < 0.12 for level in levels),
                max(map(abs, samples)) <= 8,
            )
            consecutive = consecutive + 1 if matches[stage] else 0
            if consecutive == 4:
                print(f"PASS {stages[stage]}")
                stage += 1
                consecutive = 0
                if stage == len(stages):
                    return
        raise ValueError(f"no sustained {stages[stage]} segment")


if __name__ == "__main__":
    try:
        check(sys.argv[1])
    except (OSError, EOFError, ValueError, wave.Error) as error:
        sys.exit(f"FAIL {error}")
