import array
import cmath
import math
from pathlib import Path
import subprocess
import sys
import wave


HERE = Path(__file__).resolve().parent
RATE = 48_000
EXPECTED_FRAMES = 2 * RATE
FRAME_TOLERANCE = 480
TONE_HZ = 440
PEAK = 12_000
EXPECTED_RMS = PEAK / (math.sqrt(2) * 32768)
FFT_SIZE = 32_768


def main_frequency(samples):
    start = (len(samples) - FFT_SIZE) // 2
    bins = [
        sample * (0.5 - 0.5 * math.cos(math.tau * i / (FFT_SIZE - 1)))
        for i, sample in enumerate(samples[start:start + FFT_SIZE])
    ]
    # Bit reversal followed by the radix 2 FFT butterfly stages.
    j = 0
    for i in range(1, FFT_SIZE):
        bit = FFT_SIZE >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j ^= bit
        if i < j:
            bins[i], bins[j] = bins[j], bins[i]
    width = 2
    while width <= FFT_SIZE:
        half = width // 2
        for offset in range(half):
            rotation = cmath.exp(-1j * math.tau * offset / width)
            for i in range(offset, FFT_SIZE, width):
                other = rotation * bins[i + half]
                bins[i], bins[i + half] = bins[i] + other, bins[i] - other
        width *= 2
    peak_bin = max(range(FFT_SIZE // 2 + 1), key=lambda i: abs(bins[i]))
    return peak_bin * RATE / FFT_SIZE


def check(path):
    with wave.open(str(path), "rb") as recording:
        rate = recording.getframerate()
        channels = recording.getnchannels()
        width = recording.getsampwidth()
        frames = recording.getnframes()
        print(f"WAV: {rate} Hz, {channels} channels, {width * 8} bits", flush=True)
        if (rate, channels, width) != (RATE, 2, 2):
            raise ValueError("expected 48000 Hz stereo with 16-bit samples")
        samples = array.array("h", recording.readframes(frames))
    if len(samples) != 2 * frames:
        raise ValueError("WAV payload does not match the header")

    left = samples[::2]
    right = samples[1::2]
    # Measure the span between the first and last sample above 1% of full scale.
    audible = [
        i for i, (l, r) in enumerate(zip(left, right)) if max(abs(l), abs(r)) > 327
    ]
    span = audible[-1] - audible[0] + 1 if audible else 0
    frame_error = frames - EXPECTED_FRAMES
    span_error = span - EXPECTED_FRAMES
    print(f"WAV frames: {frames} ({frame_error:+d} from {EXPECTED_FRAMES})")
    print(f"Tone span: {span} frames ({span_error:+d} from {EXPECTED_FRAMES})")
    if span < FFT_SIZE:
        raise ValueError("no sustained tone for FFT")

    failures = []
    for name, channel in (("left", left), ("right", right)):
        tone = channel[audible[0]:audible[-1] + 1]
        frequency = main_frequency(tone)
        rms = math.sqrt(sum(sample * sample for sample in tone) / span) / 32768
        print(f"{name}: FFT peak {frequency:.2f} Hz, RMS {rms:.6f} of full scale")
        if abs(frequency - TONE_HZ) > 2:
            failures.append(f"{name} frequency outside 440 +/- 2 Hz")
        if not math.isclose(rms, EXPECTED_RMS, rel_tol=0.10):
            failures.append(f"{name} RMS more than 10% from {EXPECTED_RMS:.6f}")
    if max(abs(frame_error), abs(span_error)) > FRAME_TOLERANCE:
        failures.append(f"frame error exceeds {FRAME_TOLERANCE}")
    if failures:
        raise ValueError(", ".join(failures))


def main():
    try:
        if len(sys.argv) == 2:
            path = Path(sys.argv[1])
        else:
            subprocess.run(["bash", "run.sh"], cwd=HERE, check=True)
            path = HERE / "work" / "out.wav"
        check(path)
    except (OSError, ValueError, wave.Error, subprocess.CalledProcessError) as error:
        print(f"FAIL: {error}", file=sys.stderr)
        return 1
    print("PASS: recorded the expected stereo tone")
    return 0


if __name__ == "__main__":
    sys.exit(main())
