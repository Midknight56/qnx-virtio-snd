# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Turn fresh guest records into the six film clips and their evidence."""

import argparse
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import wave

from check import STILLS, captions, check, extract_frame
from render import gate_frame, join_clips, mix_frame, save_scenes, save_tone, terminal_frame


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


def lines(root, name):
    return (root / name).read_text(encoding="utf-8").splitlines()


def match(records, pattern):
    for line in records:
        if re.search(pattern, line):
            return line
    raise ValueError(f"Missing required terminal evidence for {pattern}")


def gate_rows(records):
    rows = []
    for line in records:
        cells = [value.strip() for value in line.strip("|").split("|")]
        if len(cells) != 4 or cells[0] not in GATE_LABELS:
            continue
        name, _, status, _ = cells
        if not re.match(r"^GREEN(?:$|[ .(])", status):
            raise ValueError(f"{name} needs a GREEN row before rendering")
        rows.append((name, GATE_LABELS[name], status.split()[0].rstrip(".")))
    if [name for name, _, _ in rows] != list(GATE_LABELS):
        raise ValueError("All eight results are required, in their original order")
    return rows


def recovery(records):
    start = 0
    for action, title in (
        ("kill_player", "Playback after the player is killed"),
        ("restart_sound", "Playback after the service restarts"),
        ("reset_device", "Playback after the device resets"),
    ):
        result = f"PASS: {action}"
        end = records.index(result, start)
        case = records[start:end]
        visible = [result, match(case, r"^PASS frequency:"),
                   match(case, r"^PASS frames:")]
        if action == "reset_device":
            visible.extend([match(case, r"^PASS: observed the sound device reset$"),
                            match(case, r"^PASS: guest logged a new vsnd:")])
        yield 4, terminal_frame(title, "T6 terminal", visible)
        start = end + 1


def render(source, output, evidence, work):
    table = gate_rows(lines(source, "gate.txt"))
    load = lines(source, "load.log")
    player = lines(source, "player.log")
    opening = [
        match(load, r"^\+\s+ls -1 /usr/lib/sndrv-ctrl-virtio_snd\.so$"),
        match(load, r"^/usr/lib/sndrv-ctrl-virtio_snd\.so$"),
        match(load, r"^vsnd: jacks=0 streams=2 chmaps=0$"),
    ]
    playback = [
        match(player, r"^\+\s+aplay .*vsnd-440-s32\.wav$"),
        match(player, r"^Playing WAVE "),
    ]
    tone = source / "out.wav"
    save_tone(output / "01-tone.mp4", tone, opening, playback)

    target = lines(source, "T3.log")
    recorded = [match(target, pattern) for pattern in (
        r"^PASS format:", r"^PASS frequency:", r"^PASS frames:", r"^Capture safety waits:",
    )]
    image = terminal_frame("Recording from the device", "T3 terminal", recorded)
    save_scenes(output / "02-record.mp4", [(8, image)], work)

    mixed = lines(source, "mix.log")
    visible = [match(lines(source / "mix", "status.log"), r"^vsnd-info .*clients=2 ")]
    visible.extend(match(mixed, f"^PASS {stage}$")
                   for stage in ("both tones", "lower volume", "mute"))
    image = mix_frame(source / "mix/out.wav", visible)
    save_scenes(output / "03-mix.mp4", [(12, image)], work)

    save_scenes(output / "04-recovery.mp4", recovery(lines(source, "T6.log")), work)

    speech = lines(source, "T7.log")
    scored = [match(speech, rf"^{speaker} recording: WER \d+\.\d+% \(limit 10%\): PASS$")
              for speaker in ("JFK", "A Poison Tree")]
    image = terminal_frame("Word error scores", "T7 terminal", scored)
    save_scenes(output / "05-speech.mp4", [(8, image)], work)

    save_scenes(output / "06-gate.mp4", [(10, gate_frame(table))], work)
    join_clips(output, tone)
    for stem, second in STILLS.items():
        extract_frame(output / f"{stem}.mp4", second, evidence / f"{stem}.png")
    (evidence / "captions.srt").write_text(captions(), encoding="utf-8")
    check(output, evidence)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("recordings", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("evidence", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="vsnd-film-render-") as temp:
        work = Path(temp)
        output = work / "film"
        evidence = work / "evidence"
        output.mkdir()
        evidence.mkdir()
        render(args.recordings, output, evidence, work)
        args.output.mkdir(parents=True, exist_ok=True)
        args.evidence.mkdir(parents=True, exist_ok=True)
        for path in output.iterdir():
            shutil.copyfile(path, args.output / path.name)
        for path in evidence.iterdir():
            shutil.copyfile(path, args.evidence / path.name)
            shutil.copyfile(path, args.output / path.name)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.SubprocessError, wave.Error) as error:
        sys.exit(f"FAIL film render: {error}")
