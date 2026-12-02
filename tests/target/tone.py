"""Write a sine tone to a PCM WAV file."""

import argparse
import math
import struct
import wave


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav")
    parser.add_argument("--rate", type=int, required=True)
    parser.add_argument("--channels", type=int, required=True)
    parser.add_argument("--format", choices=("S16", "S32"), required=True)
    parser.add_argument("--seconds", type=float, required=True)
    parser.add_argument("--frequency", type=float, required=True)
    args = parser.parse_args()
    if not (args.rate > 0 and args.channels > 0 and math.isfinite(args.seconds)
            and args.seconds > 0 and 0 < args.frequency < args.rate / 2):
        parser.error("invalid WAV format, duration or frequency")
    frame_count = round(args.rate * args.seconds)
    width = 2 if args.format == "S16" else 4
    amplitude = 12_000 << (8 * width - 16)
    frame_size = width * args.channels
    if not (0 < frame_count and frame_size <= 0xffff and
            args.rate * frame_size <= 0xffffffff and frame_count * frame_size <= 0xffffffff - 36):
        parser.error("tone does not fit in a WAV file")

    sample = struct.Struct("<h" if width == 2 else "<i")
    step = math.tau * args.frequency / args.rate
    with wave.open(args.wav, "wb") as wav:
        wav.setparams((args.channels, width, args.rate, frame_count, "NONE", "NONE"))
        for offset in range(0, frame_count, 4096):
            end = min(offset + 4096, frame_count)
            data = bytearray()
            for i in range(offset, end):
                data.extend(sample.pack(round(amplitude * math.sin(step * i))) * args.channels)
            wav.writeframesraw(data)


if __name__ == "__main__":
    main()
