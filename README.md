# Virtio sound driver for QNX

## Judging criteria at a glance

**Technological Implementation**. The driver plays and records audio and lets apps share playback. All 8 gate rows were GREEN in a run that started from a fresh boot. Check it: [Driver](src/qnx/card.c) · [Full test run](evidence/gate-lead-ed02686.md)

**Design**. The driver sends only audio blocks that are ready and leaves space for the app to write more. All twelve takes in the second batch passed. Check it: [Playback code](src/qnx/pcm_play.c) · [Repeat test](evidence/5-O.md)

**Potential Impact**. Developers can check how their apps play audio in a virtual machine. The playback test passed all 64 format cases. Check it: [Playback test](tests/target/t5.sh) · [Format results](evidence/5-O4.md)

**Innovation & AI Creativity**. The speech check plays a clip through the driver, records the output and checks which words survived. The *A Poison Tree* recording had a word error rate of 0.99%. Check it: [Speech test](tests/target/t7.sh) · [Speech results](evidence/t7-speech.md)

## In short

SDP 8.0 has no driver for QEMU's virtio sound device. This driver adds one. Apps can play and record sound through the QNX sound service. The project is at version 0.1.

## Try it

Install the kit, quick start image and host packages in [Build and run](BUILD.md). For the full test run, also install the packages below. The speech check needs internet access to fetch its samples and speech package.

```bash
sudo apt install build-essential curl ffmpeg pulseaudio pulseaudio-utils
```

From the project folder, point `QVM_IMG` at your quick start output folder and run these commands.

```bash
export QVM_IMG=/path/to/output
source ~/qnx800/qnxsdp-env.sh
./scripts/build.sh
./scripts/gate.sh
```

The gate starts and stops its own guests. It runs without a window and routes audio away from the speakers. It prints a table and saves the logs under `build/`.

## Check it

- The full run covers startup, playback, recording, mixing, repeated use, recovery and speech. [Full test run](evidence/gate-lead-ed02686.md)
- The recovery test stops a player, restarts the sound service and checks that a device reset happened. [Recovery results](evidence/5-N.md)
- The repeat and format checks verify the recorded audio. [Repeat results](evidence/5-O.md) · [Format results](evidence/5-O4.md)
- The speech results include source links for the recordings. [Speech results](evidence/t7-speech.md)

## Limits

Testing used QEMU only. A physical virtio host remains untested. With the mixer off, `io-snd` plays 8000, 16000 and 32000 Hz input at 48000 Hz. It plays 11025 and 22050 Hz input at 44100 Hz. Timing under host load remains open. The tests count underruns, which are times when playback runs out of data. The strict timing run is pending. [Format and timing results](evidence/5-O4.md)

[Design](DESIGN.md) · [Build and run](BUILD.md) · [Licence](LICENSE)
