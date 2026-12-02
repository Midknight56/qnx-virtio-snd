import argparse
import os
import struct
import wave
from pathlib import Path


HEADER = struct.Struct("<4sI4s4sIHHIIHH4sI")
FRAME_SIZE = 4
PLAYBACK_RATE = 48000


def recording_rate(stream):
    header = stream.read(HEADER.size)
    if len(header) != HEADER.size:
        raise ValueError("missing recording header")
    riff, _, wav, fmt, fmt_size, pcm, channels, rate, byte_rate, align, bits, data, _ = (
        HEADER.unpack(header)
    )
    if (riff, wav, fmt, fmt_size, pcm, channels, align, bits, data) != (
        b"RIFF", b"WAVE", b"fmt ", 16, 1, 2, FRAME_SIZE, 16, b"data"
    ) or rate not in (44100, 48000) or byte_rate != rate * FRAME_SIZE:
        raise ValueError("expected the recorder's stereo S16 WAV")
    return rate


def mark(source):
    with source.open("rb") as stream:
        size = os.fstat(stream.fileno()).st_size
        if not size:
            return 0
        recording_rate(stream)
        # Skip any partial frame that was being written at the mark.
        return (size - HEADER.size + FRAME_SIZE - 1) // FRAME_SIZE


def capture(source, start, input_frames, output):
    with source.open("rb") as stream:
        rate = recording_rate(stream)
        end = os.fstat(stream.fileno()).st_size
        frames = (end - HEADER.size) // FRAME_SIZE - start
        # Allow a short tail in the live file. Input is padded after the speech.
        if input_frames <= 0 or start < 0 or frames <= 0 or (
            frames + rate // 4 < input_frames * rate // PLAYBACK_RATE
        ):
            raise ValueError("recording has too few new frames")
        stream.seek(HEADER.size + start * FRAME_SIZE)
        samples = stream.read(frames * FRAME_SIZE)
    if len(samples) != frames * FRAME_SIZE:
        raise ValueError("recording changed while it was being read")
    if all(-32 < sample < 32 for (sample,) in struct.iter_unpack("<h", samples)):
        raise ValueError("recording has no signal")
    with wave.open(str(output), "wb") as clip:
        clip.setparams((2, 2, rate, 0, "NONE", ""))
        clip.writeframes(samples)
    print(f"Captured {frames} stereo frames at {rate} Hz")


def main():
    parser = argparse.ArgumentParser(description="Read new frames from an open WAV recorder.")
    parser.add_argument("source", type=Path)
    parser.add_argument("start", type=int, nargs="?")
    parser.add_argument("input_frames", type=int, nargs="?")
    parser.add_argument("output", type=Path, nargs="?")
    args = parser.parse_args()
    try:
        if args.start is None:
            print(mark(args.source))
        elif args.input_frames is None or args.output is None:
            parser.error("capture requires a start, input frame count and output path")
        else:
            capture(args.source, args.start, args.input_frames, args.output)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Capture: {error}\n")


if __name__ == "__main__":
    main()
