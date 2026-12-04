# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Verify the clips, joined film, captions, stills and words on screen."""

import argparse
from decimal import Decimal
from importlib import import_module
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


CHIME_STEM = "07-chime"
CHIME_DURATION = 18
OPENING_SECONDS = 10
CHIME_STEPS = (
    (0, "A car warning cuts in while other sound plays."),
    (OPENING_SECONDS, "The seatbelt chime stops when the warning starts."),
    (12, "Both chimes play through the same sound device."),
    (14, "Another user cannot open playback directly."),
)
CLIPS = {
    "01-tone": "The driver loads on a fresh boot. Hear its first tone.",
    "02-record": "The driver records a tone from the sound device.",
    "03-mix": "The driver plays two tones together, lowers the volume and mutes both.",
    "04-recovery": "Sound comes back after the test stops the player, restarts the service and resets the device.",
    CHIME_STEM: CHIME_STEPS[0][1],
    "05-speech": "The test checks the recorded words, then plays the recording back.",
    "06-gate": "All eleven checks passed in a fresh run.",
}
FILM_ORDER = (CHIME_STEM, *(stem for stem in CLIPS if stem != CHIME_STEM))
GATE_LABELS = {
    "S0": "Sound card starts",
    "T1": "Driver messages and sound streams",
    "T2": "Tone playback",
    "T3": "Tone recording",
    "T4": "Two players, volume and mute",
    "T5": "Sound formats and repeated use",
    "T6": "Sound comes back after a stop or reset",
    "T7": "Recorded speech",
    "T8": "Car warnings and playback access",
    "T10": "Warning chime time limit",
    "T11": "Playback starts again after a stop",
}
STILL_SOURCES = ("01-tone", "03-mix", "04-recovery", CHIME_STEM, "06-gate")
CUE_CLIPS = {
    "opening": "01-tone", "mix": "03-mix", "quiet": "03-mix", "mute": "03-mix",
    "player_before_kill": "04-recovery", "after_kill": "04-recovery",
    "after_restart": "04-recovery", "after_reset": "04-recovery",
    "speech": "05-speech", "readback": "05-speech",
}
BANNED = re.compile(
    r"pulseaudio|co[d]ex|cl[a]ude|sandbox|simulated|"
    r"(?<![a-z0-9])(?:pulse|g[p]t|ai|fake)(?![a-z0-9])", re.I
)
DASH = re.compile(r"[^\W\d_]\s*[-\u2010-\u2015\u2212]\s*[^\W\d_]")
MANUAL_OWNERSHIP = re.compile(r"\bchown\b", re.I)
SIZE = (1920, 1080)
FPS = 30
RATE = 48000


def media(tool, *args):
    return subprocess.check_output([tool, *map(str, args)], timeout=180)


def probe(path):
    if not path.is_file():
        raise ValueError(f"Missing {path.name}")
    return json.loads(media("ffprobe", "-v", "error", "-show_streams", "-of", "json", path))["streams"]


def stamp(seconds):
    minute, second = divmod(seconds, 60)
    return f"00:{minute:02d}:{second:02d},000"


def captions(durations):
    start = 0
    blocks = []
    for stem, duration in durations.items():
        words = CLIPS[stem]
        steps = CHIME_STEPS if stem == CHIME_STEM else ((0, words),)
        ends = [second for second, _ in steps[1:]] + [duration]
        for (begin, caption), end in zip(steps, ends, strict=True):
            blocks.append(f"{len(blocks) + 1}\n{stamp(start + begin)} --> {stamp(start + end)}\n{caption}")
        start += duration
    return "\n\n".join(blocks) + "\n"


def check_captions(path, durations):
    actual = path.read_text(encoding="utf-8")
    for block in actual.strip().split("\n\n"):
        words = " ".join(block.splitlines()[2:])
        if BANNED.search(words) or DASH.search(words) or re.search(r"\b[ST]\d+\b", words):
            raise ValueError("Blocked words, test codes or a dash between words in captions")
    if actual != captions(durations):
        raise ValueError("Captions differ from the approved words or clip times")


def extract_frame(clip, second, destination):
    media("ffmpeg", "-v", "error", "-y", "-ss", second, "-threads", 2,
          "-i", clip, "-frames:v", 1, "-threads", 1, destination)


def frame_hash(path):
    return media("ffmpeg", "-v", "error", "-threads", 1, "-i", path,
                 "-frames:v", 1, "-pix_fmt", "rgb24", "-f", "md5", "-")


def check_stills(output, evidence, work, stills):
    for name, (stem, second) in stills.items():
        file = evidence / f"{name}.png"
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


def check_words(film, report, work, total):
    frames = work / "frames"
    frames.mkdir()
    media("ffmpeg", "-v", "error", "-threads", 2, "-i", film,
          "-vf", rf"select=not(mod(n\,{FPS * 2}))", "-fps_mode", "vfr",
          "-threads", 1, frames / "%03d.png")
    images = sorted(frames.glob("*.png"))
    seconds = range(0, total, 2)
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


def audio_samples(file):
    raw = media("ffmpeg", "-v", "error", "-i", file, "-map", "0:a:0",
                "-ar", RATE, "-ac", 2, "-f", "s16le", "-")
    return memoryview(raw).cast("h")


def sound_window(samples, start, duration):
    first = round(start * RATE) * 2
    size = round(duration * RATE) * 2
    view = samples[first:first + size]
    if first < 0 or len(view) != size:
        raise ValueError("Audio cue runs outside the film")
    return view


def tone_level(stereo, frequency):
    mono = stereo[::2]
    step = math.tau * frequency / RATE
    sine = sum(sample * math.sin(step * i) for i, sample in enumerate(mono))
    cosine = sum(sample * math.cos(step * i) for i, sample in enumerate(mono))
    return 2 * math.hypot(sine, cosine) / (len(mono) * 32768)


def check_chime_sound(samples, *, compressed=False):
    # Use the same interval detector as the guest chime test.
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests" / "target"))
    try:
        tones = import_module("t9-chime-check").spans(samples)
    finally:
        sys.path.pop(0)
    if compressed:
        # Audio encoding can make a transition resemble a different pitch for one window.
        tones = [tone for tone in tones if tone[1] - tone[0] > RATE // 200]
    elif len(tones) == 5:
        seatbelt, boundary, warning = tones[1:4]
        # One measurement window can contain parts of both adjacent tones.
        if (seatbelt[2] == 550 and warning[2] == 1100
                and boundary[:2] == [seatbelt[1], warning[0]]
                and boundary[1] - boundary[0] == RATE // 200):
            del tones[2]
    expected = ((880, 200), (550, None), (1100, 160), (660, 200))
    if len(tones) != len(expected):
        raise ValueError(f"Expected 4 chime tones, found {len(tones)}")
    for (start, end, detected), (pitch, duration) in zip(tones, expected, strict=True):
        if detected != pitch:
            raise ValueError(f"Chime tone expected {pitch} Hz, found {detected} Hz")
        lower, upper = (5, 9) if pitch == 880 else (9, 14)
        if not lower * RATE <= start < end <= upper * RATE:
            raise ValueError("Chime sound falls outside its expected scene")
        ms = (end - start) * 1000 / RATE
        if duration is None:
            if not 35 <= ms < 190:
                raise ValueError(f"Expected a shortened seatbelt tone, found {ms:g} ms")
        elif abs(ms - duration) > 20:
            raise ValueError(f"Chime tone {pitch} Hz expected {duration} ms, found {ms:g} ms")
    if tones[2][0] - tones[1][1] > 0.2 * RATE:
        raise ValueError("The warning does not cut in after the interrupted tone")
    if tones[2][0] >= OPENING_SECONDS * RATE:
        raise ValueError("The warning starts after the opening line")


def check_chime_terminal(words):
    if MANUAL_OWNERSHIP.search(words):
        raise ValueError("Manual ownership command on screen")


def check_chime_words(clip, work):
    anchors = (
        (4, (r"\bBoot\s+time\s*:\s*\w{3}\s+\d", r"cat /var/log/chime-start\.log",
             r"/bin/sh /etc/startup/start_chimed\.sh", r"/dev/chime",
             r"root\s+51700.{0,60}pcmC[0O]D[0O]p", r"chimed.{0,40}\b40f\b")),
        (8, (r"printf.{0,35}ding.{0,35}/dev/chime",)),
        (9.9, (r"chime seatbelt", r"chime warn")),
        (11, (r"chime seatbelt", r"chime warn")),
        (13, (r"chime seatbelt", r"chime warn")),
        (17, (r"playback opens refused for another user",)),
    )
    for second, required in anchors:
        caption = next(words for start, words in reversed(CHIME_STEPS) if start <= second)
        frame = work / "chime.png"
        extract_frame(clip, second, frame)
        words = read_frame(frame)
        check_chime_terminal(words)
        if (BANNED.search(words) or caption.lower().rstrip(".") not in words.lower() or
                any(not re.search(pattern, words, re.I) for pattern in required)):
            raise ValueError(f"Chime scene text missing at {second} s: {words}")
    print("PASS All four chime captions and terminal steps are readable.")
    print("PASS No manual ownership command in the chime text checks.")


def check_audio(path, tone_clip, timeline=None):
    samples = audio_samples(path)
    first = audio_samples(tone_clip)
    if len(samples) <= 10 * RATE * 2 or max(map(abs, samples[10 * RATE * 2:]), default=0) < 512:
        raise ValueError("Missing captured audio after the opening")
    if len(first) < 10 * RATE * 2:
        raise ValueError("First tone clip audio is too short")
    peak = max(map(abs, samples))
    if peak > 32768 * 10 ** (-3 / 20):
        raise ValueError("The joined film audio exceeds the -3 dBFS limit")
    if timeline is None:
        raise ValueError("The film audio cues are missing")
    cues = timeline["cues"]
    total = sum(timeline["durations"].values())
    if len(samples) < total * RATE * 2:
        raise ValueError("Joined audio is too short")
    # The player kill preserves the lower mixer setting from T4.
    for name, pitch, minimum, offsets in (
        ("opening", 440, 0.12, (0.6, 4.5)),
        ("player_before_kill", 660, 0.05, (0.4,)),
        ("after_kill", 440, 0.05, (0.6, 4.5)),
        ("after_restart", 440, 0.12, (0.6, 4.5)),
        ("after_reset", 440, 0.12, (0.6, 4.5)),
    ):
        for offset in offsets:
            if tone_level(sound_window(samples, cues[name] + offset, 0.5), pitch) < minimum:
                raise ValueError(f"Missing recorded {pitch} Hz tone at {name}")
    if tone_level(sound_window(first, cues["opening"] - CHIME_DURATION + 0.6, 1), 440) < 0.12:
        raise ValueError("The first tone clip is missing its recorded tone")
    mixed = sound_window(samples, cues["mix"] + 0.55, 1)
    quiet = sound_window(samples, cues["quiet"] + 0.55, 1)
    for pitch in (440, 660):
        full = tone_level(mixed, pitch)
        reduced = tone_level(quiet, pitch)
        if full < 0.18 or not 0.15 < reduced / full < 0.42:
            raise ValueError(f"The mix or lower volume is missing its {pitch} Hz tone")
    if max(map(abs, sound_window(samples, cues["mute"] + 0.6, 1))) > 64:
        raise ValueError("Sound remains after the mixer is muted")
    for name in ("speech", "readback"):
        voice = sound_window(samples, cues[name] + 1, 7)
        if sum(sample * sample for sample in voice) / len(voice) < 256 ** 2:
            raise ValueError(f"Recorded speech is too quiet at {name}")
    if max(map(abs, samples[(total - timeline["durations"]["06-gate"] + 1) * RATE * 2:])) > 8:
        raise ValueError("Unexpected sound in the final test table")
    check_chime_sound(sound_window(samples, 0, CHIME_DURATION), compressed=True)
    print("PASS First tone, mix, lower volume, mute, all recovery tones and both speech passes.")
    print(f"PASS Film audio peak {20 * math.log10(peak / 32768):.2f} dBFS.")


def check_timeline(path):
    timeline = json.loads(path.read_text(encoding="utf-8"))
    durations = timeline["durations"]
    if tuple(durations) != FILM_ORDER or any(type(value) is not int or value <= 0
                                                for value in durations.values()):
        raise ValueError("The numbered clips need positive durations in order")
    total = sum(durations.values())
    if durations["01-tone"] != 10 or total >= 180 or durations["06-gate"] >= total / 2:
        raise ValueError("The first tone must be 10 seconds and live footage must fill most of the film")
    if durations[CHIME_STEM] != CHIME_DURATION:
        raise ValueError("The chime scene must be 18 seconds")
    starts = {}
    cursor = 0
    for stem, duration in durations.items():
        starts[stem] = cursor
        cursor += duration
    cues = timeline["cues"]
    if cues.keys() != CUE_CLIPS.keys() or any(
        not starts[stem] <= cues[name] < starts[stem] + durations[stem]
        for name, stem in CUE_CLIPS.items()
    ):
        raise ValueError("A required sound cue is missing or outside its clip")
    stills = timeline["stills"]
    if stills.keys() != set(STILL_SOURCES) or any(
        stem != name or not 0 <= second < durations[stem]
        for name, (stem, second) in stills.items()
    ):
        raise ValueError("The stills must come from their named clips")
    if not re.fullmatch(r"[0-9a-f]{7,40}", timeline.get("commit", "")):
        raise ValueError("The recording commit is missing")
    return timeline


def check_gate_words(clip, work, commit, duration):
    frame = work / "gate.png"
    extract_frame(clip, duration - 1 / FPS, frame)
    words = read_frame(frame)
    if commit not in words.lower() or any(label.lower() not in words.lower()
                                          for label in GATE_LABELS.values()):
        raise ValueError(f"Final frame needs the recording commit and all eleven check labels: {words}")
    if len(re.findall(r"\bGREEN\b", words)) != len(GATE_LABELS):
        raise ValueError(f"Final frame needs eleven green results: {words}")
    print(f"PASS Final frame shows all eleven green results and recording commit {commit}.")


def check(output, evidence):
    timeline = check_timeline(output / "timeline.json")
    durations = timeline["durations"]
    total = sum(durations.values())
    joined = output / "virtio-sound.mp4"
    packets = []
    for stem, duration in durations.items():
        path = output / f"{stem}.mp4"
        check_video(path, duration, stem != "06-gate")
        packets.extend(video_packets(path))
    check_video(joined, total, True)
    if packets != video_packets(joined):
        raise ValueError("The joined film differs from the sequence of numbered clips")
    check_audio(joined, output / "01-tone.mp4", timeline)
    scene = output / f"{CHIME_STEM}.mp4"
    chime_samples = audio_samples(scene)
    check_chime_sound(chime_samples, compressed=True)
    peak = max(map(abs, chime_samples))
    if peak > 32768 * 10 ** (-3 / 20):
        raise ValueError("The chime scene audio exceeds the -3 dBFS limit")
    print("PASS Four chime pitches and lengths match in the clip and joined film.")
    print(f"PASS Chime scene audio peak {20 * math.log10(peak / 32768):.2f} dBFS.")
    report = evidence / "word-check.txt"
    try:
        check_captions(evidence / "captions.srt", durations)
    except (OSError, ValueError) as error:
        report.write_text(f"FAIL {error}\n", encoding="utf-8")
        raise
    print("PASS Ten caption blocks match the clip and scene boundaries.")
    with tempfile.TemporaryDirectory(prefix="vsnd-film-check-") as temporary:
        work = Path(temporary)
        check_stills(output, evidence, work, timeline["stills"])
        check_chime_words(scene, work)
        check_gate_words(output / "06-gate.mp4", work, timeline["commit"], durations["06-gate"])
        check_words(joined, report, work, total)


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
