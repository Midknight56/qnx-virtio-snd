"""Check the chime capture and the service request records."""

import argparse
from array import array
from pathlib import Path
import subprocess
import sys
import tempfile
import wave

from wavcheck import Channel


RATE = 48000
WINDOW = RATE // 200
PATTERNS = ((880, 200), (1100, 160), (660, 200), *((550, 200),) * 4)
EXPECTED = (*PATTERNS, *PATTERNS, (550, None), (1100, 160), (660, 200))
PITCHES = (550, 660, 880, 1100)


def require(ok, message):
    if not ok:
        raise ValueError(message)


def spans(samples):
    active = []
    for offset in range(0, len(samples) // 2 - WINDOW + 1, WINDOW):
        section = samples[2 * offset:2 * (offset + WINDOW):2]
        if max(section) < 1000 or min(section) > -1000:
            continue
        meter = Channel(RATE // 1000)
        for frame, sample in enumerate(section, offset):
            meter.measure(sample, frame)
        frequency = meter.frequency(RATE)
        pitch = min(PITCHES, key=lambda candidate: abs(frequency - candidate))
        if abs(frequency - pitch) > 45:
            continue
        if active and pitch == active[-1][2] and offset <= active[-1][1] + 2 * WINDOW:
            active[-1][1] = offset + WINDOW
        else:
            active.append([offset, offset + WINDOW, pitch])
    return active


def check_audio(path):
    with wave.open(str(path), "rb") as wav:
        require((wav.getframerate(), wav.getnchannels(), wav.getsampwidth()) ==
                (RATE, 2, 2), "Unexpected chime recording format")
        samples = array("h", wav.readframes(wav.getnframes()))
    if sys.byteorder != "little":
        samples.byteswap()
    tones = spans(samples)
    require(len(tones) == len(EXPECTED),
            f"Expected {len(EXPECTED)} tone intervals, found {len(tones)}")

    with tempfile.TemporaryDirectory() as directory:
        clip = Path(directory) / "tone.wav"
        for index, ((start, end, detected), (pitch, duration)) in enumerate(zip(tones, EXPECTED), 1):
            require(detected == pitch, f"Tone {index}: expected {pitch} Hz, found {detected} Hz")
            ms = (end - start) * 1000 / RATE
            if duration is None:
                require(35 <= ms < 190, f"Expected a shortened seatbelt tone, found {ms:g} ms")
            else:
                require(abs(ms - duration) <= 20,
                        f"Tone {index}: expected {duration} ms, found {ms:g} ms")
            trim = 2 * WINDOW
            middle = samples[2 * (start + trim):2 * (end - trim)]
            if sys.byteorder != "little":
                middle.byteswap()
            with wave.open(str(clip), "wb") as wav:
                wav.setparams((2, 2, RATE, 0, "NONE", ""))
                wav.writeframes(middle.tobytes())
            result = subprocess.run([
                sys.executable, str(Path(__file__).with_name("wavcheck.py")), str(clip),
                "--rate", str(RATE), "--channels", "2", "--format", "S16",
                "--frequency", str(pitch), "--rms-min", "0.10", "--rms-max", "0.40",
                "--frames", str(end - start - 2 * trim), "--max-short", "0",
                "--silence-ms", "3",
            ], capture_output=True, text=True)
            require(result.returncode == 0, f"Tone {index}, {pitch} Hz:\n{result.stdout}")
    print("PASS recorded pitch and length for 17 tones, including the interrupted tone")


def check_log(path):
    log = path.read_text().splitlines()
    require("ready uid=51700 gid=51700 playback=SCHED_FIFO priority=40" in log,
            "Service readiness, credentials or priority record missing")
    lines = [line.split() for line in log if line.startswith("chime ")]
    expected = ["ding", "warn", "seatbelt"] * 2 + ["seatbelt", "warn"]
    events = {}
    for _, serial, name, stage, ns in lines:
        record = events.setdefault(int(serial), {"name": name})
        require(record["name"] == name and stage not in record, "Inconsistent chime record")
        record[stage] = int(ns)
    require(list(sorted(events)) == list(range(1, 9)), "Expected eight service requests")
    for index, name in enumerate(expected, 1):
        event = events[index]
        require(event["name"] == name, f"Unexpected request {index}")
        require(all(stage in event for stage in ("arrived", "written", "played")),
                f"First period record missing for chime {index}")
        require(event["arrived"] <= event["written"] <= event["played"],
                f"Wrong event order for chime {index}")
        require("stopped" not in event, f"Service stopped chime {index} early")
        if index != 7:
            require(event.get("finished", 0) >= event["played"],
                    f"Completion missing for chime {index}")
    require(events[7]["played"] < events[8]["arrived"], "Replacement sent before seatbelt played")
    require(events[8]["played"] < events[7]["played"] + 1160000000,
            "Replacement started after the seatbelt's full duration")
    require(events[8]["arrived"] <= events[7]["superseded"] <= events[8]["written"],
            "Service did not replace the active seatbelt request")
    print("PASS all requests logged with first write and first playback")
    print("PASS warning began while seatbelt was still due")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav", type=Path)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    try:
        check_log(args.log)
        check_audio(args.wav)
    except (KeyError, OSError, ValueError, wave.Error) as error:
        parser.exit(1, f"Chime check: {error}\n")


if __name__ == "__main__":
    main()
