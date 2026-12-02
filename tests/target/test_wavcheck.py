import math
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import wave


TARGET = Path(__file__).resolve().parent
RATE = 48_000
FRAMES = 48_000


class WavcheckTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        self.wav = Path(work.name) / "tone.wav"

    def write_tone(self, *, rate=RATE, frames=FRAMES, hz=440, amplitude=12_000,
                   mute=None, mute_right=None):
        samples = bytearray()
        for i in range(frames):
            value = round(amplitude * math.sin(math.tau * hz * i / rate))
            if mute and mute[0] <= i < mute[1]:
                value = 0
            right = 0 if mute_right and mute_right[0] <= i < mute_right[1] else value
            samples.extend(struct.pack("<hh", value, right))
        with wave.open(str(self.wav), "wb") as wav:
            wav.setparams((2, 2, rate, 0, "NONE", "NONE"))
            wav.writeframes(samples)

    def check(self, failed=None, *, fmt="S16", extra=()):
        run = subprocess.run(
            [sys.executable, str(TARGET / "wavcheck.py"), str(self.wav),
             "--rate", str(RATE), "--channels", "2", "--format", fmt,
             "--frequency", "440", "--rms-min", "0.24", "--rms-max", "0.28",
             "--frames", str(FRAMES), *extra],
            capture_output=True, text=True,
        )
        self.assertEqual(run.returncode, int(failed is not None), run.stderr + run.stdout)
        checks = {line.split()[1].rstrip(":"): line.split()[0]
                  for line in run.stdout.splitlines()}
        self.assertEqual(len(run.stdout.splitlines()), 5, run.stdout)
        self.assertEqual(checks, {
            name: "FAIL" if failed == name or
            (failed == "format" and name in ("frequency", "RMS", "silence"))
            else "PASS"
            for name in ("format", "frequency", "RMS", "silence", "frames")
        }, run.stdout)

    def test_good_tone(self):
        self.write_tone()
        self.check()

    def test_wrong_frequency(self):
        self.write_tone(hz=445)
        self.check("frequency")

    def test_frequency_tolerance_edges(self):
        for hz in (439, 441):
            with self.subTest(hz=hz):
                self.write_tone(hz=hz)
                self.check()

    def test_five_millisecond_gap(self):
        self.write_tone(mute=(9_600, 9_840))
        self.check("silence")

    def test_right_channel_gap(self):
        self.write_tone(mute_right=(9_600, 9_840))
        self.check("silence")

    def test_low_level(self):
        self.write_tone(amplitude=1_000)
        self.check("RMS")

    def test_1200_frames_short(self):
        self.write_tone(frames=FRAMES - 1200)
        self.check("frames")

    def test_960_frames_short(self):
        self.write_tone(frames=FRAMES - 960)
        self.check()

    def test_961_frames_short(self):
        self.write_tone(frames=FRAMES - 961)
        self.check("frames")

    def test_10_frames_long(self):
        self.write_tone(frames=FRAMES + 10)
        self.check("frames")

    def test_wrong_rate(self):
        self.write_tone(rate=44_100)
        self.check("format")

    def test_trim_lead_and_tail(self):
        self.write_tone(mute=(0, 480), mute_right=(FRAMES - 480, FRAMES))
        self.check(extra=("--lead-ms", "10", "--tail-ms", "10"))

    def test_generated_s32_tone(self):
        subprocess.run(
            [sys.executable, str(TARGET / "tone.py"), str(self.wav),
             "--rate", str(RATE), "--channels", "2", "--format", "S32",
             "--seconds", "1", "--frequency", "440"],
            check=True, capture_output=True, text=True,
        )
        self.check(fmt="S32")


class GateTest(unittest.TestCase):
    def setUp(self):
        work = tempfile.TemporaryDirectory()
        self.addCleanup(work.cleanup)
        root = Path(work.name)
        self.scripts = root / "scripts"
        self.scripts.mkdir()
        self.target = root / "tests" / "target"
        self.target.mkdir(parents=True)
        shutil.copyfile(TARGET.parents[1] / "scripts" / "gate.sh", self.scripts / "gate.sh")

    def test_gate_runs_existing_scripts(self):
        for number in range(2, 8):
            (self.target / f"t{number}.sh").write_text(
                f"echo 'ran T{number}'\nexit {number % 2}\n", encoding="utf-8",
            )
        run = subprocess.run(["bash", str(self.scripts / "gate.sh")],
                             capture_output=True, text=True)
        self.assertEqual(run.returncode, 1, run.stdout + run.stderr)
        for number in range(2, 8):
            color = "RED" if number % 2 else "GREEN"
            row = next(line for line in run.stdout.splitlines() if line.startswith(f"| T{number} |"))
            self.assertIn(f"| {color} (ran T{number}) |", row)
        (self.target / "t7.sh").unlink()
        run = subprocess.run(["bash", str(self.scripts / "gate.sh")],
                             capture_output=True, text=True)
        self.assertIn("| T7 | Speech check | RED (not built) |", run.stdout)


if __name__ == "__main__":
    unittest.main(verbosity=2)
