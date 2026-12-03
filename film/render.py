# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Replay a timed dumb terminal capture and draw the final test table."""

from collections import deque
from functools import lru_cache
import json
from pathlib import Path
import subprocess

from PIL import Image, ImageDraw, ImageFont

from check import BANNED, FPS, SIZE, media


BACKGROUND = "#101c23"
PANEL = "#081318"
TEXT = "#f5f2ea"
SUBTLE = "#a9bec5"
GREEN = "#9ee9b8"
FONTS = Path("/usr/share/fonts/truetype/dejavu")
VIDEO = ("-c:v", "libx264", "-threads", "3", "-preset", "fast",
         "-crf", "17", "-pix_fmt", "yuv420p", "-movflags", "+faststart")
AUDIO = ("-c:a", "aac", "-b:a", "192k")


@lru_cache
def font(name, size):
    return ImageFont.truetype(str(FONTS / f"DejaVu{name}.ttf"), size)


def require_allowed(*lines):
    if BANNED.search("\n".join(lines)):
        raise ValueError("Blocked text in a terminal frame")


class Terminal:
    def __init__(self, width, height):
        self.width = width
        self.rows = deque([[" "] * width], maxlen=height)
        self.column = 0

    def line_feed(self):
        self.rows.append([" "] * self.width)

    def put(self, char):
        if self.column == self.width:
            self.column = 0
            self.line_feed()
        self.rows[-1][self.column] = char
        self.column += 1

    def feed(self, output):
        for char in output:
            if char == "\r":
                self.column = 0
            elif char == "\n":
                self.line_feed()
            elif char == "\b":
                self.column = max(0, self.column - 1)
            elif char == "\t":
                self.column = min(self.width, (self.column // 8 + 1) * 8)
            elif char == "\a":
                continue
            elif char.isprintable():
                self.put(char)
            else:
                raise ValueError(f"Unexpected terminal control {char!r}. Use a dumb terminal.")

    def image(self, caption, validate=None):
        lines = ["".join(row).rstrip() for row in self.rows]
        require_allowed(caption, *lines)
        if validate is not None:
            validate("\n".join(lines))
        image = Image.new("RGB", SIZE, BACKGROUND)
        draw = ImageDraw.Draw(image)
        draw.rectangle((23, 59, 1896, 957), fill=PANEL)
        draw.text((43, 21), "Virtio Sound Driver", fill=GREEN, font=font("Sans-Bold", 25))
        for row, line in enumerate(lines):
            draw.text((43, 70 + row * 35), line, fill=TEXT, font=font("SansMono", 32))
        draw.text((43, 977), caption, fill=SUBTLE, font=font("Sans", 27))
        return image


def read_cast(path):
    with path.open(encoding="utf-8") as source:
        header = json.loads(next(source))
        if header["version"] != 2 or (header["width"], header["height"]) != (92, 25):
            raise ValueError("Expected a 92 column, 25 row terminal recording")
        visible = []
        for second, kind, data in map(json.loads, source):
            if kind == "o":
                visible.append((second, data))
            elif kind == "r" and data != "92x25":
                raise ValueError("The guest terminal size changed during capture")
    if not visible:
        raise ValueError("The terminal recording is empty")
    prompt = ""
    for second, chunk in visible:
        prompt += chunk
        if prompt.endswith("QNX# "):
            return visible, second
    raise ValueError("The guest prompt is missing from the terminal recording")


def terminal_frames(events, times, caption, *, validate=None):
    terminal = Terminal(92, 25)
    next_event = iter(events)
    event = next(next_event, None)
    pixels = None
    previous_caption = None
    for second in times:
        changed = False
        while event is not None and event[0] <= second:
            terminal.feed(event[1])
            changed = True
            event = next(next_event, None)
        words = caption(second) if callable(caption) else caption
        if changed or pixels is None or words != previous_caption:
            pixels = terminal.image(words, validate).tobytes()
            previous_caption = words
        yield pixels


def gate_frame(rows):
    image = Image.new("RGB", SIZE, BACKGROUND)
    draw = ImageDraw.Draw(image)
    draw.text((94, 100), "Virtio Sound Driver", fill=GREEN, font=font("Sans-Bold", 30))
    draw.text((91, 168), "Every test is green", fill=TEXT, font=font("Sans-Bold", 66))
    draw.rounded_rectangle((96, 312, 1824, 944), radius=20, fill=PANEL)
    columns = (135, 320, 1534)
    for x, label in zip(columns, ("Test", "Checks", "Result")):
        draw.text((x, 350), label, fill=SUBTLE, font=font("Sans-Bold", 27))
    for row, fields in enumerate(rows):
        y = 413 + row * 62
        require_allowed(*fields)
        draw.line((134, y - 10, 1786, y - 10), fill="#39505a", width=1)
        for x, value, color in zip(columns, fields, (TEXT, TEXT, GREEN)):
            draw.text((x, y), value, fill=color, font=font("SansMono", 32))
    return image


def save_terminal(clip, frames, audio):
    width, height = SIZE
    command = ["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pixel_format", "rgb24",
               "-video_size", f"{width}x{height}", "-framerate", str(FPS), "-i", "pipe:0",
               "-i", str(audio), *VIDEO, *AUDIO, str(clip)]
    with subprocess.Popen(command, stdin=subprocess.PIPE) as encoder:
        try:
            for rgb in frames:
                encoder.stdin.write(rgb)
            encoder.stdin.close()
            if encoder.wait(timeout=120):
                raise ValueError(f"Could not encode {clip.name}")
        finally:
            if encoder.poll() is None:
                encoder.terminate()


def save_gate(clip, image, work, duration):
    source = work / "gate.png"
    image.save(source)
    media("ffmpeg", "-v", "error", "-y", "-loop", 1, "-framerate", FPS, "-i", source,
          "-t", duration, "-an", *VIDEO, clip)


def join_clips(output, durations, audio, work):
    manifest = work / "join.concat"
    manifest.write_text("".join(f"file '{output / f'{stem}.mp4'}'\nduration {duration}\n"
                                for stem, duration in durations.items()), encoding="utf-8")
    media("ffmpeg", "-v", "error", "-y", "-f", "concat", "-safe", 0, "-auto_convert", 0,
          "-i", manifest, "-i", audio, "-map", "0:v:0", "-map", "1:a:0", "-c:v", "copy",
          *AUDIO, "-movflags", "+faststart", output / "virtio-sound.mp4")
