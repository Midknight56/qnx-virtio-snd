# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Draw the captured terminal text and waveforms, then write the videos."""

import array
from functools import lru_cache
import os
from pathlib import Path
import subprocess
import sys
import textwrap
import wave

from PIL import Image, ImageDraw, ImageFont

from check import BANNED, CLIPS, FPS, SIZE, TOTAL, media


BACKGROUND = "#101c23"
PANEL = "#081318"
EDGE = "#39505a"
TEXT = "#f5f2ea"
SUBTLE = "#a9bec5"
GREEN = "#9ee9b8"
FONTS = Path(os.environ.get("VSND_FILM_FONTS", "/usr/share/fonts/truetype/dejavu"))
RATE = 48000
TONE_START = 4
VIDEO = ("-c:v", "libx264", "-threads", "3", "-preset", "fast",
         "-crf", "17", "-pix_fmt", "yuv420p")


@lru_cache
def font(name, size):
    return ImageFont.truetype(str(FONTS / f"DejaVu{name}.ttf"), size)


def require_allowed(*lines):
    if BANNED.search(" ".join(lines)):
        raise ValueError("Blocked text in a film frame")


def sheet(title):
    require_allowed(title)
    image = Image.new("RGB", SIZE, BACKGROUND)
    draw = ImageDraw.Draw(image)
    draw.text((96, 151), "VIRTIO SOUND", fill=GREEN, font=font("Sans-Bold", 28), anchor="ls")
    draw.text((92, 246), title, fill=TEXT, font=font("Sans-Bold", 67), anchor="ls")
    return image, draw


def panel(draw, left, width, label):
    draw.rounded_rectangle((left, 302, left + width, 940), radius=20,
                           fill=PANEL, outline=EDGE, width=2)
    draw.text((left + 38, 366), label, fill=SUBTLE, font=font("Sans-Bold", 25), anchor="ls")
    draw.line((left + 38, 398, left + width - 38, 398), fill=EDGE, width=2)


def terminal(draw, width, lines, label, size, gap):
    require_allowed(label, *lines)
    panel(draw, 96, width, label)
    mono = font("SansMono", size)
    wrap = int((width - 76) / mono.getlength("0"))
    y = 464
    for line in lines:
        parts = textwrap.wrap(line, width=wrap, subsequent_indent="  ",
                              break_long_words=False, break_on_hyphens=False) or [""]
        color = GREEN if line.startswith("PASS") or line.endswith(": PASS") else TEXT
        for part in parts:
            if y >= 910 or mono.getlength(part) > width - 76:
                raise ValueError("Terminal text does not fit in the picture")
            draw.text((134, y), part, fill=color, font=mono, anchor="ls")
            y += gap


def terminal_frame(title, label, lines):
    image, draw = sheet(title)
    terminal(draw, 1728, lines, label, 35, 67)
    return image


def gate_frame(rows):
    image, draw = sheet("Every test is green")
    panel(draw, 96, 1728, "Fresh test run")
    columns = (135, 317, 1534)
    for x, label in zip(columns, ("Test", "Checks", "Result")):
        draw.text((x, 445), label, fill=SUBTLE, font=font("Sans-Bold", 24), anchor="ls")
    for row, fields in enumerate(rows):
        y = 501 + row * 55
        require_allowed(*fields)
        draw.line((134, y + 11, 1786, y + 11), fill=EDGE, width=1)
        for x, word, color in zip(columns, fields, (TEXT, TEXT, GREEN)):
            draw.text((x, y), word, fill=color, font=font("SansMono", 31), anchor="ls")
    return image


def read_samples(path):
    with wave.open(str(path), "rb") as recording:
        if (recording.getframerate(), recording.getnchannels(), recording.getsampwidth()) != (RATE, 2, 2):
            raise ValueError("Expected a stereo recording at 48000 samples per second")
        samples = array.array("h", recording.readframes(recording.getnframes()))
    if sys.byteorder != "little":
        samples.byteswap()
    return samples[::2]


def chart(draw, label):
    panel(draw, 1104, 720, label)
    left, top, right, bottom = 1142, 439, 1786, 868
    for y in (top, (top + bottom) // 2, bottom):
        draw.line((left, y, right, y), fill=EDGE, width=2)
    return left, top, right, bottom


def tone_frames(recording, loaded, player):
    samples = read_samples(recording)
    before, draw = sheet("Driver loads and plays a tone")
    terminal(draw, 974, loaded, "Fresh boot", 31, 52)
    chart(draw, "Recorded output")

    playing, draw = sheet("Driver loads and plays a tone")
    terminal(draw, 974, [*loaded, "", *player], "Driver and player", 27, 47)
    left, top, right, bottom = chart(draw, "Recorded output")
    center = (top + bottom) / 2
    scale = (bottom - top) / 65536
    start_frame = TONE_START * FPS
    width = right - left
    span = RATE * 28 // 1000
    blanks = before.tobytes(), playing.tobytes()
    for frame in range(CLIPS["01-tone"][0] * FPS):
        if frame < start_frame:
            yield blanks[frame >= 2 * FPS]
            continue
        offset = min((frame - start_frame) * RATE // FPS, len(samples) - span)
        shot = playing.copy()
        ImageDraw.Draw(shot).line(
            [(left + i, round(center - samples[offset + i * span // width] * scale))
             for i in range(width + 1)],
            fill=GREEN, width=4,
        )
        yield shot.tobytes()


def mix_frame(recording, lines):
    samples = read_samples(recording)
    image, draw = sheet("Two programs share one output")
    terminal(draw, 974, lines, "T4 terminal", 28, 51)
    left, top, right, bottom = chart(draw, "Recorded mix")
    center = (top + bottom) // 2
    scale = (bottom - top) / 65536
    width = right - left
    for i in range(width):
        block = samples[i * len(samples) // width:(i + 1) * len(samples) // width]
        draw.line((left + i, center - max(0, max(block)) * scale,
                   left + i, center - min(0, min(block)) * scale), fill=GREEN)
    return image


def tone_audio(path):
    delay = TONE_START * 1000
    return ("-i", str(path), "-map", "0:v:0", "-map", "1:a:0",
            "-af", f"adelay={delay}:all=1,apad", "-ar", str(RATE), "-c:a", "aac", "-b:a", "192k")


def save_tone(clip, recording, loaded, player):
    width, height = SIZE
    cmd = ["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pixel_format", "rgb24",
           "-video_size", f"{width}x{height}", "-framerate", str(FPS), "-i", "pipe:0",
           *tone_audio(recording), "-t", str(CLIPS["01-tone"][0]), *VIDEO,
           "-movflags", "+faststart", str(clip)]
    with subprocess.Popen(cmd, stdin=subprocess.PIPE) as encoder:
        try:
            for rgb in tone_frames(recording, loaded, player):
                encoder.stdin.write(rgb)
            encoder.stdin.close()
            if encoder.wait(timeout=120):
                raise ValueError("Could not encode the opening clip")
        finally:
            if encoder.poll() is None:
                encoder.terminate()


def save_scenes(clip, scenes, work):
    manifest = work / f"{clip.stem}.concat"
    entries = []
    for index, (seconds, image) in enumerate(scenes):
        file = work / f"{clip.stem}.{index}.png"
        image.save(file)
        entries.append(f"file {file.name}\nduration {seconds}\n")
    entries.append(f"file {file.name}\n")
    manifest.write_text("".join(entries), encoding="utf-8")
    media("ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", 1, "-i", manifest,
          "-t", CLIPS[clip.stem][0], "-vf", f"fps={FPS}", "-an", *VIDEO,
          "-movflags", "+faststart", clip)


def join_clips(output, recording):
    manifest = output / "join.concat"
    manifest.write_text("".join(f"file {stem}.mp4\nduration {seconds}\n"
                                for stem, (seconds, _) in CLIPS.items()), encoding="utf-8")
    try:
        media("ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", 1,
              "-auto_convert", 0, "-i", manifest, *tone_audio(recording), "-t", TOTAL, "-c:v", "copy",
              "-movflags", "+faststart", output / "virtio-sound.mp4")
    finally:
        manifest.unlink()
