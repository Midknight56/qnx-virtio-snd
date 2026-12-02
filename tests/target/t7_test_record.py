import struct
import tempfile
import unittest
import wave
from pathlib import Path

from t7_record import capture, mark


class CaptureTest(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.source = Path(directory.name) / "out.wav"
        self.output = Path(directory.name) / "clip.wav"
        # The live recorder leaves the sizes unset until it closes.
        self.header = struct.pack(
            "<4sI4s4sIHHIIHH4sI",
            b"RIFF", 36, b"WAVE", b"fmt ", 16, 1, 2, 48000,
            192000, 4, 16, b"data", 0,
        )
        self.history = struct.pack("<hh", 20000, 20000) * 48000
        self.source.write_bytes(self.header + self.history)

    def append(self, samples):
        with self.source.open("ab") as stream:
            stream.write(samples)

    def test_reads_only_new_frames_from_open_recorder(self):
        start = mark(self.source)
        samples = struct.pack("<hhhhhh", 1200, 800, 0, 0, 0, 0)
        self.append(samples * 16000)
        capture(self.source, start, 48000, self.output)
        with wave.open(str(self.output), "rb") as clip:
            self.assertEqual(clip.getparams()[:4], (2, 2, 48000, 48000))
            self.assertEqual(clip.readframes(48000), samples * 16000)

    def test_first_clip_starts_with_an_empty_recorder(self):
        self.source.write_bytes(b"")
        start = mark(self.source)
        self.append(self.header + self.history)
        capture(self.source, start, 48000, self.output)
        self.assertTrue(self.output.is_file())

    def test_accepts_the_default_recorder_rate(self):
        header = bytearray(self.header)
        struct.pack_into("<II", header, 24, 44100, 176400)
        self.source.write_bytes(header)
        start = mark(self.source)
        self.append(self.history[:176400] + b"\xff")
        capture(self.source, start, 48000, self.output)
        with wave.open(str(self.output), "rb") as clip:
            self.assertEqual(clip.getparams()[:4], (2, 2, 44100, 44100))

    def test_rejects_no_new_frames(self):
        with self.assertRaises(ValueError):
            capture(self.source, mark(self.source), 48000, self.output)

    def test_rejects_short_recording(self):
        start = mark(self.source)
        self.append(self.history[:4000])
        with self.assertRaises(ValueError):
            capture(self.source, start, 48000, self.output)

    def test_rejects_silence(self):
        start = mark(self.source)
        self.append(bytes(192000))
        with self.assertRaises(ValueError):
            capture(self.source, start, 48000, self.output)

    def test_rejects_wrong_format(self):
        self.source.write_bytes(self.header.replace(b"WAVE", b"XXXX"))
        with self.assertRaises(ValueError):
            mark(self.source)


if __name__ == "__main__":
    unittest.main()
