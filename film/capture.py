# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Cut the live terminal and device sound together and add the final test table."""

import argparse
import array
from bisect import bisect_right
import json
import math
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import wave

from check import (CHIME_DURATION, CHIME_STEM, CHIME_STEPS, CLIPS, FPS, RATE,
                   captions, check, check_chime_sound, check_chime_terminal, extract_frame)
from render import gate_frame, join_clips, read_cast, save_gate, save_terminal, terminal_frames


GATE_LABELS = {
    "S0": "Fresh boot and counts",
    "T1": "Core protocol and stream logic",
    "T2": "440 Hz playback",
    "T3": "Six seconds of 440 Hz capture",
    "T4": "Two playback clients, volume and mute",
    "T5": "Format matrix and repeated use",
    "T6": "Recovery",
    "T7": "Speech check",
}
GATE_SECONDS = 8
SAMPLES_PER_FRAME = RATE // FPS


def gate_rows(path):
    rows = []
    for line in path.read_text(encoding="utf-8").splitlines():
        cells = [value.strip() for value in line.strip("|").split("|")]
        if len(cells) != 4 or cells[0] not in GATE_LABELS:
            continue
        name, _, status, _ = cells
        if not re.match(r"^GREEN(?:$|[ .(])", status):
            raise ValueError(f"{name} needs a GREEN row before rendering")
        rows.append((name, GATE_LABELS[name], "GREEN"))
    if [name for name, _, _ in rows] != list(GATE_LABELS):
        raise ValueError("All eight results are required, in their original order")
    return rows


def read_device(path):
    with wave.open(str(path), "rb") as source:
        if (source.getframerate(), source.getnchannels(), source.getsampwidth()) != (RATE, 2, 2):
            raise ValueError("Expected a stereo 48000 Hz 16 bit device recording")
        return array.array("h", source.readframes(source.getnframes()))


def save_audio(path, samples):
    with wave.open(str(path), "wb") as output:
        output.setparams((2, 2, RATE, 0, "NONE", ""))
        output.writeframes(samples.tobytes())


def shorten_speech_wait(marks, events, prompt):
    bounds = marks["sections"]["05-speech"]
    start, end = bounds[2:4]
    changes = [start, *(time - prompt for time, _ in events if start < time - prompt < end), end]
    before, after = max(zip(changes, changes[1:]), key=lambda pair: pair[1] - pair[0])
    if after - before > 4:
        bounds[2:4] = [start, before + 1, after - 1, end]


def cut(source, marks):
    used = array.array("h")
    audio_at_prompt = marks["audio_at_prompt"]
    durations, cues, audio, ranges = {}, {}, {}, {}
    cursor = 0
    for stem, bounds in marks["sections"].items():
        frames = []
        samples = array.array("h")
        for start, end in zip(bounds[::2], bounds[1::2], strict=True):
            begin, finish = round(start * FPS), round(end * FPS)
            if not 0 <= begin < finish or frames and begin <= frames[-1]:
                raise ValueError(f"Invalid cut in {stem}")
            for name, when in marks["cues"].items():
                if start <= when < end:
                    cues[name] = cursor + (len(frames) - begin) / FPS + when
            first = (audio_at_prompt + begin * SAMPLES_PER_FRAME) * 2
            last = (audio_at_prompt + finish * SAMPLES_PER_FRAME) * 2
            if last > len(source):
                raise ValueError(f"Incomplete device audio for {stem}")
            samples.extend(source[first:last])
            frames.extend(range(begin, finish))
        duration = math.ceil(len(frames) / FPS)
        hold = duration * FPS - len(frames)
        frames.extend([frames[-1]] * hold)
        samples.extend(array.array("h", [0]) * hold * SAMPLES_PER_FRAME * 2)
        durations[stem] = duration
        cursor += duration
        audio[stem] = samples
        ranges[stem] = frames
        used.extend(samples)
    limit = 32767 * 10 ** (-4.5 / 20)
    peak = max(map(abs, used))
    gain = min(1, limit / max(1, peak))
    for stem, samples in audio.items():
        if gain < 1:
            audio[stem] = array.array("h", (round(sample * gain) for sample in samples))
    durations["06-gate"] = GATE_SECONDS
    if tuple(durations) != tuple(stem for stem in CLIPS if stem != CHIME_STEM) or durations["01-tone"] != 10:
        raise ValueError("Expected the opening and all five follow on clips")
    stills = {"01-tone": ["01-tone", round(cues["opening"] + 3, 2)],
              "03-mix": ["03-mix", round(cues["mix"] - durations["01-tone"] -
                                        durations["02-record"] + 1.6, 2)],
              "06-gate": ["04-recovery", round(cues["after_reset"] -
                                               sum(list(durations.values())[:3]) + 2, 2)]}
    return {"durations": durations, "cues": cues, "stills": stills}, audio, ranges


def render_chime(source, output, work):
    events, prompt = read_cast(source / "terminal.cast")
    marks = json.loads((source / "marks.json").read_text(encoding="utf-8"))
    first = marks["audio_at_prompt"] * 2
    count = CHIME_DURATION * RATE * 2
    samples = read_device(source / "device.wav")[first:first + count]
    if first < 0 or len(samples) != count:
        raise ValueError("Incomplete chime device audio")
    check_chime_sound(samples)
    limit = 32767 * 10 ** (-4.5 / 20)
    gain = min(1, limit / max(1, max(map(abs, samples))))
    if gain < 1:
        samples = array.array("h", (round(sample * gain) for sample in samples))
    clip_audio = work / "chime.wav"
    save_audio(clip_audio, samples)
    starts, words = zip(*CHIME_STEPS)

    def caption_at(second):
        return words[bisect_right(starts, round(second - prompt, 6)) - 1]

    times = (prompt + frame / FPS for frame in range(CHIME_DURATION * FPS))
    save_terminal(output / f"{CHIME_STEM}.mp4",
                  terminal_frames(events, times, caption_at, validate=check_chime_terminal), clip_audio)
    return samples


def render(source, chime_source, output, evidence, work):
    table = gate_rows(source / "gate.txt")
    events, prompt = read_cast(source / "terminal.cast")
    marks = json.loads((source / "marks.json").read_text(encoding="utf-8"))
    shorten_speech_wait(marks, events, prompt)
    timeline, audio, ranges = cut(read_device(source / "device.wav"), marks)
    durations = {stem: CHIME_DURATION if stem == CHIME_STEM else timeline["durations"][stem]
                 for stem in CLIPS}
    timeline["durations"] = durations
    for cue in ("speech", "readback"):
        timeline["cues"][cue] += CHIME_DURATION
    timeline["stills"][CHIME_STEM] = [CHIME_STEM, 17]
    samples = array.array("h")
    for stem in durations:
        if stem == CHIME_STEM:
            samples.extend(render_chime(chime_source, output, work))
            continue
        if stem == "06-gate":
            save_gate(output / "06-gate.mp4", gate_frame(table), work, GATE_SECONDS)
            samples.extend(array.array("h", [0]) * GATE_SECONDS * RATE * 2)
            continue
        clip_audio = work / "clip.wav"
        save_audio(clip_audio, audio[stem])
        save_terminal(output / f"{stem}.mp4",
                      terminal_frames(events, (prompt + n / FPS for n in ranges[stem]), CLIPS[stem]), clip_audio)
        samples.extend(audio[stem])
    joined_audio = work / "joined.wav"
    save_audio(joined_audio, samples)
    join_clips(output, durations, joined_audio, work)
    (output / "timeline.json").write_text(json.dumps(timeline, indent=2) + "\n", encoding="utf-8")
    for name, (stem, second) in timeline["stills"].items():
        extract_frame(output / f"{stem}.mp4", second, evidence / f"{name}.png")
    (evidence / "captions.srt").write_text(captions(durations), encoding="utf-8")
    check(output, evidence)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recordings", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("evidence", type=Path)
    parser.add_argument("--chime", type=Path)
    args = parser.parse_args()
    chime_source = args.chime or args.recordings / "chime"
    with tempfile.TemporaryDirectory(prefix="vsnd-film-render-") as temp:
        work = Path(temp)
        output = work / "film"
        evidence = work / "evidence"
        output.mkdir()
        evidence.mkdir()
        render(args.recordings, chime_source, output, evidence, work)
        args.output.mkdir(parents=True, exist_ok=True)
        args.evidence.mkdir(parents=True, exist_ok=True)
        for path in output.iterdir():
            shutil.copyfile(path, args.output / path.name)
        for path in evidence.iterdir():
            shutil.copyfile(path, args.evidence / path.name)
            shutil.copyfile(path, args.output / path.name)
        original = args.output / "source"
        take_files = ("terminal.cast", "device.wav", "marks.json")
        base_files = (*take_files, "gate.txt", "record-check.txt", "speech-check.txt")
        for origin, destination, names in (
            (args.recordings, original, base_files),
            (chime_source, original / "chime", take_files),
        ):
            if origin.resolve() != destination.resolve():
                destination.mkdir(parents=True, exist_ok=True)
                for name in names:
                    shutil.copyfile(origin / name, destination / name)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError, wave.Error) as error:
        sys.exit(f"FAIL film render: {error}")
