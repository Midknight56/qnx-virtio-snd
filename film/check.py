# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Verify the clips, joined film, captions, stills and words on screen."""

import argparse
from decimal import Decimal
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


CLIPS = {
    "01-tone": (10, "The driver loads on a fresh boot. Hear its first tone."),
    "02-record": (8, "T3 records the tone from the device."),
    "03-mix": (12, "T4 plays two tones together, lowers the volume and mutes both."),
    "04-recovery": (12, "T6 plays again after the player is killed, the service restarts and the device resets."),
    "05-speech": (8, "T7 compares speech read back from the recording with the original words."),
    "06-gate": (10, "Every row in the fresh test run is green."),
}
STILLS = {"01-tone": 6, "03-mix": 4, "06-gate": 4}
BANNED = re.compile(
    r"qemu|pulseaudio|helper|helper|sandbox|simulated|"
    r"(?<![a-z0-9])(?:pulse|gpt|ai|fake)(?![a-z0-9])", re.I
)
DASH = re.compile(r"[^\W\d_]\s*[-\u2010-\u2015\u2212]\s*[^\W\d_]")
SIZE = (1920, 1080)
FPS = 30
TOTAL = sum(seconds for seconds, _ in CLIPS.values())


def media(tool, *args):
    return subprocess.check_output([tool, *map(str, args)], timeout=180)


def probe(path):
    if not path.is_file():
        raise ValueError(f"Missing {path.name}")
    return json.loads(media("ffprobe", "-v", "error", "-show_streams", "-of", "json", path))["streams"]


def stamp(seconds):
    minutes, second = divmod(seconds, 60)
    return f"00:{minutes:02d}:{second:02d},000"


def captions():
    start = 0
    blocks = []
    for number, (duration, words) in enumerate(CLIPS.values(), 1):
        end = start + duration
        blocks.append(f"{number}\n{stamp(start)} --> {stamp(end)}\n{words}")
        start = end
    return "\n\n".join(blocks) + "\n"


def check_captions(path):
    actual = path.read_text(encoding="utf-8")
    for block in actual.strip().split("\n\n"):
        words = " ".join(block.splitlines()[2:])
        if BANNED.search(words) or DASH.search(words):
            raise ValueError("Blocked words or a dash between words in captions")
    if actual != captions():
        raise ValueError("Captions differ from the approved words or clip times")


def extract_frame(clip, second, destination):
    media("ffmpeg", "-v", "error", "-y", "-ss", second, "-threads", 2,
          "-i", clip, "-frames:v", 1, "-threads", 1, destination)


def frame_hash(path):
    return media("ffmpeg", "-v", "error", "-threads", 1, "-i", path,
                 "-frames:v", 1, "-pix_fmt", "rgb24", "-f", "md5", "-")


def check_stills(output, evidence, work):
    for stem, second in STILLS.items():
        file = evidence / f"{stem}.png"
        streams = probe(file)
        if len(streams) != 1:
            raise ValueError(f"{file.name}: expected one image")
        stream = streams[0]
        if (stream["codec_name"], stream["width"], stream["height"]) != ("png", *SIZE):
            raise ValueError(f"{file.name}: expected a 1920 by 1080 PNG")
        reference = work / "reference.png"
        extract_frame(output / f"{stem}.mp4", second, reference)
        if frame_hash(file) != frame_hash(reference):
            raise ValueError(f"{file.name}: pixels differ from the clip at {second} s")
        print(f"PASS {file.name} matches the clip at {second} s.")


def read_frame(path):
    result = subprocess.run(
        ["tesseract", str(path), "stdout", "-l", "eng", "--psm", "11"],
        check=True, capture_output=True, text=True, timeout=30,
        env={**os.environ, "OMP_THREAD_LIMIT": "1"},
    )
    return " ".join(result.stdout.split())


def check_words(film, report, work):
    frames = work / "frames"
    frames.mkdir()
    media("ffmpeg", "-v", "error", "-threads", 2, "-i", film,
          "-vf", rf"select=not(mod(n\,{FPS * 2}))", "-fps_mode", "vfr",
          "-threads", 1, frames / "%03d.png")
    images = sorted(frames.glob("*.png"))
    seconds = range(0, TOTAL, 2)
    if len(images) != len(seconds):
        raise ValueError("Missing film frames for the word check")
    rows = []
    blocked = []
    for second, image in zip(seconds, images):
        words = read_frame(image)
        if not words or BANNED.search(words):
            blocked.append(f"{second} s")
        rows.append(f"{stamp(second)} | {words}")
    if blocked:
        status = "FAIL Blocked words or unreadable text at " + ", ".join(blocked)
    else:
        status = f"PASS {len(rows)} frames at 2 s intervals. No blocked words found."
    report.write_text("\n".join([status, "", *rows]) + "\n", encoding="utf-8")
    if blocked:
        raise ValueError(status)
    print(status)


def check_video(path, duration, audio):
    streams = probe(path)
    video = streams[0]
    shape = (video["codec_name"], video["width"], video["height"], video["avg_frame_rate"])
    if video["codec_type"] != "video" or shape != ("h264", *SIZE, f"{FPS}/1"):
        raise ValueError(f"{path.name}: expected 1920 by 1080 video at {FPS} frames per second")
    if Decimal(video["duration"]) != duration or int(video["nb_frames"]) != duration * FPS:
        raise ValueError(f"{path.name}: frame count or length is incorrect")
    if len(streams) != 1 + audio or (audio and streams[1]["codec_name"] != "aac"):
        raise ValueError(f"{path.name}: unexpected audio streams")
    print(f"PASS {path.name}. {duration} s. 1920 x 1080.")


def video_packets(path):
    return media("ffprobe", "-v", "error", "-select_streams", "v:0", "-show_packets",
                 "-show_data_hash", "sha256", "-show_entries", "packet=data_hash",
                 "-of", "csv=p=0", path).splitlines()


def check_audio(path, opening):
    def audio_samples(file):
        raw = media("ffmpeg", "-v", "error", "-i", file, "-map", "0:a:0",
                    "-ar", 48000, "-ac", 2, "-f", "s16le", "-")
        return memoryview(raw).cast("h")

    samples = audio_samples(path)
    first = audio_samples(opening)
    tone = samples[5 * 96000:9 * 96000]
    if len(first) < 9 * 96000 or len(samples) < TOTAL * 96000 or max(map(abs, tone)) < 8000:
        raise ValueError("The first tone is missing or the audio is too short")
    if tone != first[5 * 96000:9 * 96000]:
        raise ValueError("The joined film tone differs from the opening clip")
    if max(map(abs, samples[11 * 96000:])) > 8:
        raise ValueError("Unexpected audio after the first tone")
    print("PASS The joined film carries the recorded tone and the later clips are silent.")


def check(output, evidence):
    if CLIPS["01-tone"][0] != 10 or TOTAL >= 180:
        raise ValueError("The opening must be 10 seconds and the joined film under 3 minutes")
    joined = output / "virtio-sound.mp4"
    packets = []
    for stem, (duration, _) in CLIPS.items():
        path = output / f"{stem}.mp4"
        check_video(path, duration, stem == "01-tone")
        packets.extend(video_packets(path))
    check_video(joined, TOTAL, True)
    if packets != video_packets(joined):
        raise ValueError("The joined film differs from the sequence of numbered clips")
    check_audio(joined, output / "01-tone.mp4")
    report = evidence / "word-check.txt"
    try:
        check_captions(evidence / "captions.srt")
    except (OSError, ValueError) as error:
        report.write_text(f"FAIL {error}\n", encoding="utf-8")
        raise
    print("PASS Six caption blocks match the clip boundaries.")
    with tempfile.TemporaryDirectory(prefix="vsnd-film-check-") as temporary:
        work = Path(temporary)
        check_stills(output, evidence, work)
        check_words(joined, report, work)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?")
    parser.add_argument("evidence", type=Path, nargs="?")
    parser.add_argument("--frame", type=Path)
    args = parser.parse_args()
    if args.frame is not None:
        words = read_frame(args.frame)
        if BANNED.search(words):
            raise ValueError(f"Blocked word in {args.frame.name}")
        if not words:
            raise ValueError(f"No text read in {args.frame.name}")
        print(f"PASS {args.frame.name}. No blocked words found.")
    elif args.output is not None and args.evidence is not None:
        check(args.output, args.evidence)
    else:
        parser.error("Provide the media and evidence folders or one frame")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(f"FAIL {error}")
