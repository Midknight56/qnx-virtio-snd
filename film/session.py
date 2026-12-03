# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""Drive a real guest shell and keep sound and terminal edit marks."""

import argparse
import fcntl
import json
import os
from pathlib import Path
import pty
import select
import shlex
import struct
import subprocess
import termios
import time
import tty


RATE = 48000
FRAME_BYTES = 4
PROMPT = b"QNX# "
SIGN_IN = b"Guest sign in: "
PLAYER = "aplay --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=7680"
MIXER = "aplay --fatal-errors -D pcmPreferredp --period-size=960 --buffer-size=3840"
SERVICE = "io-snd -c /tmp/io_snd_virtio.conf </dev/null >/tmp/sound.log 2>&1"
READY = "waitfor /dev/snd/controlC0 5"
RAW = ("-f", "s16le", "-ar", str(RATE), "-ac", "2")


class Session:
    def __init__(self, name, port, work, recordings):
        self.qvm = ["bash", str(Path.cwd() / "tools/qvm")]
        self.name = name
        self.port = port
        self.work = work
        self.recordings = recordings
        self.raw = work / "device.raw"
        self.sections = {}
        self.cues = {}

    def elapsed(self):
        return time.monotonic() - self.start

    def audio_position(self):
        return self.raw.stat().st_size // FRAME_BYTES

    def receive(self, timeout=20):
        deadline = time.monotonic() + timeout
        data = b""
        while time.monotonic() < deadline:
            if not select.select([self.terminal], [], [], deadline - time.monotonic())[0]:
                break
            data += os.read(self.terminal, 65536)
            if data.endswith(SIGN_IN):
                os.write(self.terminal, b"qnxuser\n")
            if data.endswith(PROMPT):
                return data
        raise ValueError(f"Guest shell did not return to its prompt: {data[-600:]!r}")

    def command(self, line, expected=None, timeout=20):
        os.write(self.terminal, line.encode() + b"\n")
        result = self.receive(timeout)
        if expected and expected not in result:
            raise ValueError(f"Guest output missing {expected!r}: {result!r}")
        return result

    def cue(self, name):
        self.cues[name] = self.elapsed()

    def start_section(self, name):
        self.sections[name] = [self.elapsed()]

    def end_section(self, name, hold=0.55):
        time.sleep(hold)
        self.sections[name].append(self.elapsed())

    def transfer(self, action, *args):
        subprocess.run([*self.qvm, action, self.name, *map(str, args)],
                       check=True, timeout=45)

    def reset_status(self, status):
        observed = subprocess.check_output(
            ["python3", "-B", "tests/target/sound_status.py", self.work / "monitor"],
            text=True, timeout=12,
        ).strip()
        if observed != status:
            raise ValueError(f"Driver device reset check expected {status}, got {observed}")

    def show_opening(self):
        self.sections["01-tone"] = [0, 10]
        self.command("uname -a", b"QNX vsnd-demo")
        time.sleep(0.35)
        self.command(SERVICE)
        self.command(f"{READY} && /tmp/vsnd-info", b"clients=0 ")
        time.sleep(0.6)
        self.cue("opening")
        self.command(f"{PLAYER} /tmp/tone-440.wav", b"Playing WAVE")
        if self.elapsed() > 9.8:
            raise ValueError("Opening tone does not fit in the first ten seconds")
        time.sleep(max(0, 10.15 - self.elapsed()))

    def show_record(self):
        self.start_section("02-record")
        record = "arecord -D hw:0,1 -f S16_LE -c 2 -r 48000 --period-size=1920 --buffer-size=7680"
        self.command(f"{record} -d 1 /tmp/warmup.wav", b"Recording WAVE")
        self.command(f"{record} -d 6 /tmp/record.wav", b"Recording WAVE")
        self.command("ls -l /tmp/record.wav", b"/tmp/record.wav")
        self.end_section("02-record", 1)
        self.transfer("get", "/tmp/record.wav", self.work)
        with (self.recordings / "record-check.txt").open("w") as report:
            subprocess.run(
                ["python3", "-B", "tests/target/wavcheck.py", self.work / "record.wav",
                 "--rate", "48000", "--channels", "2", "--format", "S16", "--frequency", "440",
                 "--rms-min", "0.17", "--rms-max", "0.18", "--frames", "288000",
                 "--max-short", "0", "--silence-ms", "1"],
                stdout=report, stderr=subprocess.STDOUT, check=True,
            )

    def show_mix(self):
        self.start_section("03-mix")
        self.command(f"{MIXER} /tmp/mix-440.wav & a=$!")
        self.cue("mix")
        self.command(f"{MIXER} /tmp/tone-660.wav & b=$!")
        time.sleep(0.4)
        self.command("/tmp/vsnd-info", b"clients=2 ")
        time.sleep(1.9)
        self.cue("quiet")
        self.command('amixer -c 0 cset "name=PCM Mixer Playback Volume" 480,480', b"480")
        time.sleep(2.0)
        self.cue("mute")
        self.command('amixer -c 0 cset "name=PCM Mixer Playback Switch" off')
        self.command('wait "$a"; wait "$b"')
        self.command('amixer -q -c 0 cset "name=PCM Mixer Playback Switch" on')
        self.end_section("03-mix")

    def show_recovery(self):
        self.start_section("04-recovery")
        self.cue("player_before_kill")
        self.command(f"{PLAYER} /tmp/tone-660.wav & player=$!")
        time.sleep(1.25)
        self.command('kill -KILL "$player"; wait "$player"')
        time.sleep(0.9)
        self.cue("after_kill")
        self.command(f"{PLAYER} /tmp/tone-440.wav", b"Playing WAVE")
        self.command('p=$(slay -p io-snd); kill -KILL "$p"; while kill -0 "$p" 2>/dev/null; do sleep 1; done')
        self.command(f"{SERVICE}; {READY}")
        self.cue("after_restart")
        self.command(f"{PLAYER} /tmp/tone-440.wav", b"Playing WAVE")
        self.reset_status("ready")
        self.command("umount /dev/snd/controlC0")
        self.reset_status("reset")
        self.command('p=$(slay -p io-snd); kill -TERM "$p"; while kill -0 "$p" 2>/dev/null; do sleep 1; done')
        self.command(f"{SERVICE}; {READY}")
        self.reset_status("ready")
        self.command("/tmp/vsnd-info", b"clients=0 ")
        self.cue("after_reset")
        self.command(f"{PLAYER} /tmp/tone-440.wav", b"Playing WAVE")
        self.end_section("04-recovery")

    def show_speech(self):
        self.start_section("05-speech")
        start = self.audio_position()
        self.cue("speech")
        self.command(f"{PLAYER} /tmp/speech.wav", b"Playing WAVE", timeout=35)
        time.sleep(0.4)
        end = self.audio_position()
        self.end_section("05-speech", 0)
        with self.raw.open("rb") as stream:
            stream.seek(start * FRAME_BYTES)
            samples = stream.read((end - start) * FRAME_BYTES)
        for filename, args in (
            ("speech-readback.wav", ("-c:a", "pcm_s32le")),
            ("speech-score.wav", ("-ar", "16000", "-ac", "1")),
        ):
            subprocess.run(["ffmpeg", "-v", "error", *RAW, "-i", "-", *args, self.work / filename],
                           input=samples, check=True, timeout=20)
            self.transfer("put", self.work / filename, "/tmp")

        self.sections["05-speech"].append(self.elapsed())
        self.command('PATH="$HOME/bin:$PATH"; export PATH')
        self.command("whisper-cli -m /tmp/ggml-base.en.bin -f /tmp/speech-score.wav "
                     "-l en -t 2 -ng -np -otxt -of /tmp/transcript", timeout=90)
        self.command("cat /tmp/transcript.txt", b"country")
        self.end_section("05-speech", 0.6)
        self.transfer("get", "/tmp/transcript.txt", self.work)
        score = self.work / "word-score.txt"
        with score.open("wb") as report:
            subprocess.run(["python3", "-B", "tests/target/t7_wer.py",
                            "tests/target/t7_expected.txt", self.work / "transcript.txt"],
                           stdout=report, check=True, timeout=15)
        (self.recordings / "speech-check.txt").write_bytes(score.read_bytes())
        self.transfer("put", score, "/tmp")
        self.sections["05-speech"].append(self.elapsed())
        self.command("cat /tmp/word-score.txt", b"WER ")
        time.sleep(0.5)
        self.cue("readback")
        self.command(f"{PLAYER} /tmp/speech-readback.wav", b"Playing WAVE", timeout=35)
        self.end_section("05-speech", 1)

    def show_chime(self):
        def at(second):
            time.sleep(max(0, second - self.elapsed()))

        at(0.6)
        boot = self.command("pidin info | sed -n 's/.*BootTime:/Boot time: /p'")
        if not any(row.startswith(b"Boot time: ") and row[11:].strip() for row in boot.splitlines()):
            raise ValueError("Boot time is missing from the terminal")
        self.command("cat /var/log/chime-start.log")
        # A clean startup can leave the log empty. Show its presence and the boot hook.
        self.command("ls -l /var/log/chime-start.log")
        self.command("sed -n '2p' /system/etc/startup/post_startup.sh",
                     b"/bin/sh /etc/startup/start_chimed.sh")
        nodes = self.command("ls -l /dev/chime /dev/snd/pcmC0D0p")
        if not any(row.split()[2:4] == [b"root", b"51700"] and row.endswith(b"/dev/snd/pcmC0D0p")
                   for row in nodes.splitlines()):
            raise ValueError("Boot playback access is missing from the terminal")
        threads = self.command("pidin -p chimed -F '%a %b %20n %p'")
        if not any(b"chimed" in row and b"40f" in row.lower().split()
                   for row in threads.splitlines()):
            raise ValueError("Chime playback priority is missing from the terminal")
        at(5.25)
        self.command(r"printf 'ding\n' > /dev/chime")
        at(9.25)
        self.command("chime seatbelt && /tmp/probe pause && chime warn")
        at(14.25)
        self.command("sudo -u qnxuser /tmp/probe deny",
                     b"PASS direct and library playback opens refused for another user")
        at(18.4)

    def record(self, mode):
        # The guest helper uses a noninteractive connection. Open its assigned
        # port with a real terminal for this one recorded shell.
        remote = "sudo -S -p 'Guest sign in: ' env ENV=/dev/null TERM=dumb PS1='QNX# ' ksh -i"
        ssh = ["sshpass", "-p", "qnxuser", "ssh", "-tt", "-o", "StrictHostKeyChecking=no",
               "-o", "UserKnownHostsFile=/dev/null", "-o", "LogLevel=ERROR",
               "-p", self.port, "qnxuser@127.0.0.1", remote]
        self.terminal, slave = pty.openpty()
        try:
            tty.setraw(slave)
            fcntl.ioctl(slave, termios.TIOCSWINSZ, struct.pack("HHHH", 25, 92, 0, 0))
            with subprocess.Popen(
                ["setsid", "--ctty", "asciinema", "rec", "--quiet", "--overwrite", "--cols", "92", "--rows", "25",
                 "-c", shlex.join(ssh), self.recordings / "terminal.cast"],
                stdin=slave, stdout=slave, stderr=slave,
            ) as recorder:
                try:
                    self.receive(30)
                    self.start = time.monotonic()
                    self.audio_at_prompt = self.audio_position()
                    if mode == "chime":
                        self.show_chime()
                    else:
                        self.show_opening()
                        self.show_record()
                        self.show_mix()
                        self.show_recovery()
                        self.show_speech()
                    os.write(self.terminal, b"exit\n")
                    recorder.wait(timeout=10)
                    if recorder.returncode:
                        raise ValueError(f"Terminal recorder exited with {recorder.returncode}")
                finally:
                    if recorder.poll() is None:
                        try:
                            os.write(self.terminal, b"\x03exit\n")
                            recorder.wait(timeout=3)
                        except (OSError, subprocess.TimeoutExpired):
                            recorder.kill()
                            recorder.wait(timeout=10)
        finally:
            os.close(slave)
            os.close(self.terminal)
        (self.recordings / "marks.json").write_text(json.dumps({
            "audio_at_prompt": self.audio_at_prompt, "sections": self.sections, "cues": self.cues,
        }, indent=2) + "\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("name")
    parser.add_argument("port")
    parser.add_argument("work", type=Path)
    parser.add_argument("recordings", type=Path)
    parser.add_argument("mode", choices=("live", "chime"), default="live", nargs="?")
    args = vars(parser.parse_args())
    mode = args.pop("mode")
    Session(**args).record(mode)


if __name__ == "__main__":
    main()
