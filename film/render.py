# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Replay a timed dumb terminal capture and draw the final test table."""

from collections import deque
from functools import lru_cache
import json
import math
from pathlib import Path
import re
import subprocess

from PIL import Image, ImageDraw, ImageFont

from check import BANNED, FPS, RATE, SIZE, media


# Studio audio gear: walnut page, brass accent, warm red for the loud end of a meter.
BACKGROUND = "#1a1208"
PANEL = "#261b0e"
TERMINAL = "#000000"
TEXT = "#f6ead7"
SUBTLE = "#d3bf9d"
BRASS = "#f0a830"
GREEN = BRASS
RED = "#e8603c"
RULE = "#5c4524"
UNLIT = "#3d2c16"
HOLD = "#ffe2a8"
SEGMENTS = 30
SEGMENT_DB = 2
FLOOR_DB = -(SEGMENTS * SEGMENT_DB)
RELEASE_DB = 1.2
HOLD_FRAMES = 20
TERMINAL_BOX = (24, 68, 1384, 918)
MIXER_BOX = (1408, 68, 1896, 918)
BAR_X = (1452, 1584)
BAR_W = 112
METER_BOTTOM = 626
SEGMENT_PX = 15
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
        draw.text((24, 12), "Virtio Sound Driver", fill=BRASS, font=font("Sans-Bold", 30))
        draw.text((1896, 28), "QNX on a QEMU test machine", fill=SUBTLE, font=font("SansMono", 18),
                  anchor="rm")
        draw.line((24, 58, 1896, 58), fill=RULE, width=1)
        # A real QNX screen is black with light text, so the terminal stays black.
        draw.rectangle(TERMINAL_BOX, fill=TERMINAL, outline=RULE)
        for row, line in enumerate(lines):
            draw.text((44, 82 + row * 33), line, fill=TEXT, font=font("SansMono", 24))
        draw.rectangle(MIXER_BOX, fill=PANEL, outline=RULE)
        draw.text((MIXER_BOX[0] + 24, 82), "MIXER", fill=BRASS, font=font("SansMono-Bold", 22))
        draw.text((MIXER_BOX[0] + 24, 114), "Sound the device played in this film", fill=SUBTLE,
                  font=font("Sans", 17))
        for channel, name in enumerate(("LEFT", "RIGHT")):
            draw.text((BAR_X[channel] + BAR_W // 2, METER_BOTTOM + 14), name, fill=TEXT,
                      font=font("SansMono-Bold", 20), anchor="mt")
        for db in range(0, FLOOR_DB, -12):
            y = meter_y(db)
            draw.line((BAR_X[1] + BAR_W + 10, y, BAR_X[1] + BAR_W + 18, y), fill=SUBTLE)
            draw.text((BAR_X[1] + BAR_W + 26, y), str(db), fill=SUBTLE, font=font("SansMono", 16),
                      anchor="lm")
        draw.rectangle((24, 950, 30, 1030), fill=BRASS)
        draw.text((48, 990), caption, fill=TEXT, font=font("Sans", 28), anchor="lm")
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


def peak_db(value):
    """Peak of a block in dBFS, or None when it is below the meter floor."""
    return None if value < 32768 * 10 ** (FLOOR_DB / 20) else 20 * math.log10(value / 32768)


def frame_levels(samples):
    """Left and right peak of every film frame, from the sound the film carries."""
    step = (RATE // FPS) * 2
    return [tuple(peak_db(max(map(abs, samples[start + channel:start + step:2])))
                  for channel in (0, 1))
            for start in range(0, len(samples) - step + 1, step)]


class Meter:
    """VU style ballistics: a bar jumps up with the sound and falls back slowly."""

    def __init__(self):
        self.shown = [FLOOR_DB, FLOOR_DB]
        self.recent = [deque(maxlen=HOLD_FRAMES) for _ in range(2)]

    def update(self, peaks):
        holds = []
        for channel, peak in enumerate(peaks):
            level = FLOOR_DB if peak is None else peak
            self.shown[channel] = max(level, self.shown[channel] - RELEASE_DB)
            self.recent[channel].append(peak)
            seen = [value for value in self.recent[channel] if value is not None]
            holds.append(max(seen) if seen else None)
        return tuple(self.shown), tuple(holds), any(peak is not None for peak in peaks)


class Readings:
    """Values the guest printed itself, read back from its terminal output."""

    CLIENTS = re.compile(r"vsnd-info \S+ playback .*?\bclients=(\d+)")
    RATE = re.compile(r"vsnd-info \S+ counters .*?\bdevice_rate=(\d+)")
    VOLUME = re.compile(r"Playback Volume'\n.*?max=(\d+).*?\n\s*: values=(\d+),(\d+)", re.S)
    SWITCH = re.compile(r"Playback Switch\" (on|off)|Playback Switch'\n.*?: values=(on|off)", re.S)

    def __init__(self):
        self.text = ""

    def feed(self, output):
        self.text += output.replace("\r", "")

    def snapshot(self):
        def last(pattern):
            found = list(pattern.finditer(self.text))
            return found[-1] if found else None

        clients, rate, volume, switch = (last(p) for p in (self.CLIENTS, self.RATE, self.VOLUME, self.SWITCH))
        return {
            "clients": int(clients[1]) if clients else None,
            "rate": int(rate[1]) if rate else None,
            "volume": (int(volume[2]), int(volume[3]), int(volume[1])) if volume else None,
            "switch": (switch[1] or switch[2]) if switch else None,
        }


def meter_y(db):
    return METER_BOTTOM - (db - FLOOR_DB) * SEGMENT_PX / SEGMENT_DB


def draw_mixer(image, readings, shown, hold, active):
    """Draw the live part of the mixer: two level bars and the readings the guest gave."""
    draw = ImageDraw.Draw(image)
    for channel in (0, 1):
        x = BAR_X[channel]
        for i in range(SEGMENTS):
            low = FLOOR_DB + i * SEGMENT_DB
            lit = shown[channel] > low
            color = (RED if low >= -6 else BRASS) if lit else UNLIT
            bottom = METER_BOTTOM - i * SEGMENT_PX
            draw.rectangle((x, bottom - SEGMENT_PX + 2, x + BAR_W, bottom), fill=color)
        centre = x + BAR_W // 2
        if hold[channel] is None:
            draw.text((centre, METER_BOTTOM + 54), "Silent", fill=SUBTLE, font=font("Sans", 24), anchor="mm")
            continue
        y = meter_y(hold[channel])
        draw.rectangle((x, y - 2, x + BAR_W, y + 1), fill=HOLD)
        draw.text((centre, METER_BOTTOM + 54), f"{hold[channel]:.1f}", fill=BRASS, font=font("SansMono-Bold", 28),
                  anchor="mm")
    draw.text((BAR_X[0] + BAR_W + 10, METER_BOTTOM + 82), "peak, dBFS", fill=SUBTLE, font=font("Sans", 16),
              anchor="mt")
    rows = [("Device output", "Signal" if active else "Silent")]
    if readings["clients"] is not None:
        rows.append(("Sound clients", str(readings["clients"])))
    if readings["rate"] is not None:
        rows.append(("Device rate", f"{readings['rate']} Hz" if readings["rate"] else "Idle"))
    if readings["switch"] is not None:
        rows.append(("Playback", "Muted" if readings["switch"] == "off" else "On"))
    if readings["volume"] is not None:
        left, right, top = readings["volume"]
        rows.append(("Volume", f"{left} of {top}" if left == right else f"{left} and {right} of {top}"))
    left = MIXER_BOX[0] + 24
    right = MIXER_BOX[2] - 24
    for number, (name, value) in enumerate(rows):
        y = METER_BOTTOM + 114 + number * 34
        draw.line((left, y - 6, right, y - 6), fill=RULE)
        draw.text((left, y + 12), name, fill=SUBTLE, font=font("Sans", 20), anchor="lm")
        draw.text((right, y + 12), value, fill=TEXT, font=font("SansMono-Bold", 22), anchor="rm")
        if name == "Volume":
            filled = round(20 * min(readings["volume"][:2]) / readings["volume"][2])
            for i in range(20):
                draw.rectangle((left + 110 + i * 8, y + 6, left + 114 + i * 8, y + 18),
                               fill=BRASS if i < filled else UNLIT)


def terminal_frames(events, times, caption, *, levels=None, validate=None):
    terminal = Terminal(92, 25)
    readings = Readings()
    meter = Meter()
    next_event = iter(events)
    event = next(next_event, None)
    base = snapshot = None
    previous_caption = None
    for number, second in enumerate(times):
        changed = False
        while event is not None and event[0] <= second:
            terminal.feed(event[1])
            readings.feed(event[1])
            changed = True
            event = next(next_event, None)
        words = caption(second) if callable(caption) else caption
        if changed or base is None or words != previous_caption:
            base = terminal.image(words, validate)
            snapshot = readings.snapshot()
            previous_caption = words
        peaks = levels[number] if levels is not None and number < len(levels) else (None, None)
        frame = base.copy()
        draw_mixer(frame, snapshot, *meter.update(peaks))
        yield frame.tobytes()


def gate_frame(rows):
    image = Image.new("RGB", SIZE, BACKGROUND)
    draw = ImageDraw.Draw(image)
    draw.text((94, 100), "Virtio Sound Driver", fill=GREEN, font=font("Sans-Bold", 30))
    draw.text((91, 168), "Every test is green", fill=TEXT, font=font("Sans-Bold", 66))
    draw.rectangle((96, 312, 1824, 944), fill=PANEL, outline=RULE)
    columns = (135, 320, 1534)
    for x, label in zip(columns, ("Test", "Checks", "Result")):
        draw.text((x, 350), label, fill=SUBTLE, font=font("Sans-Bold", 27))
    for row, fields in enumerate(rows):
        y = 413 + row * 62
        require_allowed(*fields)
        draw.line((134, y - 10, 1786, y - 10), fill=RULE, width=1)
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
