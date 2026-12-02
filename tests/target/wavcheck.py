"""Check a PCM WAV recording against expected tone and frame counts."""

import argparse
from dataclasses import dataclass
import math
import struct
import wave


@dataclass
class Channel:
    gap_frames: int
    previous: int = 0
    periods: int = 0
    period_frames: float = 0.0
    last_crossing: float | None = None
    squares: int = 0
    silent: int = 0
    longest_silence: int = 0

    def measure(self, sample, frame):
        if sample == 0:
            self.silent += 1
            if self.silent > self.longest_silence:
                self.longest_silence = self.silent
            return
        # Count periods only within continuous audio. Crossings at short
        # runs of zeros sit at the midpoint of the run.
        if self.silent >= self.gap_frames:
            self.last_crossing = None
        elif self.previous < 0 < sample:
            if self.silent:
                crossing = frame - (self.silent + 1) / 2
            else:
                crossing = frame - 1 - self.previous / (sample - self.previous)
            if self.last_crossing is not None:
                self.periods += 1
                self.period_frames += crossing - self.last_crossing
            self.last_crossing = crossing
        self.silent = 0
        self.previous = sample
        self.squares += sample * sample

    def frequency(self, rate):
        return rate * self.periods / self.period_frames if self.periods else 0.0


def measure(wav, lead, tail, silence_ms, analyze):
    width, rate = wav.getsampwidth(), wav.getframerate()
    channels, count = wav.getnchannels(), wav.getnframes()
    gap_frames = math.ceil(silence_ms * rate / 1000)
    meters = [Channel(gap_frames) for _ in range(channels)] if analyze else []
    start = round(lead * rate / 1000)
    end = count - round(tail * rate / 1000)
    samples = struct.Struct("<" + ("h" if width == 2 else "i") * channels) if analyze else None
    for offset in range(0, count, 4096):
        requested = min(4096, count - offset)
        data = wav.readframes(requested)
        if len(data) != requested * width * channels:
            raise ValueError("WAV payload is shorter than its header")
        if samples and offset < end and offset + requested > start and start < end:
            first = max(0, start - offset) * samples.size
            last = min(requested, end - offset) * samples.size
            for i, frame in enumerate(samples.iter_unpack(data[first:last])):
                for meter, sample in zip(meters, frame):
                    meter.measure(sample, i + offset + first // samples.size)
    return meters, max(0, end - start)


def report(passed, name, detail):
    print(f"{'PASS' if passed else 'FAIL'} {name}: {detail}")
    return passed


def check(args):
    signal_checks = ("frequency", "RMS", "silence")
    try:
        with wave.open(args.wav, "rb") as wav:
            rate, channels = wav.getframerate(), wav.getnchannels()
            bits, frames = 8 * wav.getsampwidth(), wav.getnframes()
            format_ok = (rate, channels, f"S{bits}") == (args.rate, args.channels, args.format)
            meters, measured_frames = measure(wav, args.lead_ms, args.tail_ms, args.silence_ms, format_ok)
    except (OSError, EOFError, ValueError, wave.Error) as error:
        report(False, "format", str(error) or "incomplete WAV header")
        for name in (*signal_checks, "frames"):
            report(False, name, "WAV could not be read")
        return 1

    results = [report(format_ok, "format",
                      f"{rate} Hz, {channels} channels, {bits} bits "
                      f"(expected {args.rate} Hz, {args.channels} channels, {args.format})")]
    if format_ok and measured_frames:
        # Ignore interpolation noise at the inclusive frequency limit.
        frequencies = [round(meter.frequency(rate), 4) for meter in meters]
        levels = [math.sqrt(meter.squares / measured_frames) / (1 << (bits - 1))
                  for meter in meters]
        if args.qemu_mono_sum:
            # QEMU v8.2.2 audio/mixeng_template.h:121 copies mono to both lanes.
            # Line 145 sums the lanes when the recorder writes a mono file.
            levels = [levels[0] / 2]
        gaps = [meter.longest_silence * 1000 / rate for meter in meters]
        results.append(report(all(meter.periods and abs(hz - args.frequency) <= 1
                                  for meter, hz in zip(meters, frequencies)),
                              "frequency", f"{values(frequencies)} Hz (expected {args.frequency:g} ± 1 Hz)"))
        results.append(report(all(args.rms_min <= level <= args.rms_max for level in levels),
                              "RMS", f"{values(levels)} (expected {args.rms_min:g} to {args.rms_max:g})"))
        results.append(report(all(gap < args.silence_ms for gap in gaps),
                              "silence", f"{values(gaps)} ms (limit under {args.silence_ms:g} ms)"))
    else:
        detail = "unexpected format" if not format_ok else "no samples after trimming"
        results.extend(report(False, name, detail) for name in signal_checks)

    short = args.frames - frames
    results.append(report(0 <= short <= args.max_short, "frames",
                          f"{frames} of {args.frames} ({short:+d} short, allowed 0 to {args.max_short})"))
    return int(not all(results))


def values(numbers):
    return ", ".join(f"{number:.6f}" for number in numbers)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav")
    parser.add_argument("--rate", type=int, required=True)
    parser.add_argument("--channels", type=int, required=True)
    parser.add_argument("--format", choices=("S16", "S32"), required=True)
    parser.add_argument("--frequency", type=float, required=True)
    parser.add_argument("--rms-min", type=float, required=True)
    parser.add_argument("--rms-max", type=float, required=True)
    parser.add_argument("--qemu-mono-sum", action="store_true",
                        help="normalize the sum of two identical lanes in a mono QEMU recording")
    parser.add_argument("--frames", type=int, required=True)
    parser.add_argument("--lead-ms", type=float, default=0)
    parser.add_argument("--tail-ms", type=float, default=0)
    parser.add_argument("--silence-ms", type=float, default=1)
    # QEMU's WAV backend loses the end of a take when it stops: 78 to 495 frames
    # short in 5 Linux guest runs (first check 5-C2 and 5-G stage 1). 960 = 20 ms at 48 kHz.
    parser.add_argument("--max-short", type=int, default=960)
    args = parser.parse_args()
    if args.qemu_mono_sum and args.channels != 1:
        parser.error("--qemu-mono-sum requires a mono recording")
    if not (args.rate > 0 and 0 < args.channels and 0 < args.frames
            and 0 < args.frequency < args.rate / 2
            and 0 <= args.rms_min <= args.rms_max <= 1
            and all(math.isfinite(value) and value >= 0 for value in (args.lead_ms, args.tail_ms))
            and math.isfinite(args.silence_ms) and args.silence_ms > 0):
        parser.error("invalid WAV expectations or trim settings")
    return check(args)


if __name__ == "__main__":
    raise SystemExit(main())
