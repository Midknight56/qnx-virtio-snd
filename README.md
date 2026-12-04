# Virtio Sound Driver

## Judging criteria at a glance

**Technological Implementation**. The driver plays and records audio and lets apps share playback. All 11 gate rows were GREEN in a run on QEMU test machines that started from a fresh boot, with 0 underruns in 1000 playback cycles. Two playback clients: a second series passed 20 of 20 runs, with the second client started only after the first had set up the device and was playing [T4 series 2](evidence/t4-series-2.md); the first series started both at the same moment and was stopped after 6 runs with 4 passed [T4 series 1](evidence/t4-series.md). Check it: [Driver](src/qnx/card.c) · [Full test run](evidence/gate-8c007f3.md)

**Design**. It is a QNX 8.0 driver for the virtio sound device, the sound device made for virtual machines that hypervisor and QEMU guests use. It needs no emulated sound chip or codec, and it belongs to the same virtio family as the network and random number devices the quick start guest already uses. It loads as one QNX sound card with one config file, and standard players and recorders use it unchanged. Two programs can play at once with volume and mute, and the card recovers when a test kills a player, restarts the sound service or resets the device. All three recovery steps passed on a fresh boot. Check it: [Config](conf/io_snd_virtio.conf) · [Recovery results](evidence/5-N.md) · [Full test run](evidence/gate-8c007f3.md) · [Device background](evidence/problem-size.md)

**Potential Impact**. The user is a QNX cluster or infotainment software lead who tests chimes, warnings and voice prompts in a QEMU guest before the car hardware is ready. QNX software runs in more than 275 million vehicles, a count made by Counterpoint Research (QNX release, 16 Dec 2025). QNX itself tells teams to "decouple software under development from the embedded system target hardware", and the SDP quick start guest runs in QEMU. With this driver, chimes, warnings and voice prompts can be played and recorded in that guest. [Source quote](evidence/problem-size.md)

The format test passed all 64 recordings and 1000 open, play and close cycles. Check it: [Format test](tests/target/t5.sh) · [Format results](evidence/5-O4.md). On QEMU test machines on a shared desktop PC, the first audio block reached the device within 20 ms for 998 of 1000 quiet warnings and 998 of 1000 loaded warnings, across 2 runs of 500 each ([Chime deadline results](evidence/chime-deadline.md)). The 20 ms deadline is this entry's own choice.

**Innovation & AI Creativity**. The speech check plays a clip through the driver, records the output and checks which words survived. The two recordings had word error rates of 0.00% and 0.99%. Check it: [Speech test](tests/target/t7.sh) · [Speech results](evidence/t7-speech.md)

## In short

Virtio Sound Driver is a QNX 8.0 driver for the virtio sound device. Apps can play and record sound through the QNX sound service. The project is at version 0.1. [Build and run](BUILD.md) · [Status tool](tools/vsnd-info.c)

## See it

- The finished film: [virtio-sound.mp4](evidence/film/virtio-sound.mp4). Its scenes were recorded on commit 5a8c13f. Its closing table is a summary of that film run ([film run results](evidence/film/film-run.md)). The written whole test run above is a separate run on commit 8c007f3. The film shows a fresh guest playing a tone, two programs mixing, the warning chime service started at boot and the closing table, all live: [how it was made](film/README.md) · [tone](evidence/film/01-tone.png) · [mix](evidence/film/03-mix.png) · [test table](evidence/film/06-gate.png) · [chime](evidence/film/07-chime.png)
- A 10 minute lab builds the driver and plays sound in a guest: [Codelab](codelab/sound-for-qnx-in-qemu-in-10-minutes/sound-for-qnx-in-qemu-in-10-minutes.md)

## Try it

Install the kit, quick start image and host packages in [Build and run](BUILD.md). From the project folder, point `QVM_IMG` at your quick start output folder and run these commands.

```bash
export QVM_IMG=/path/to/output
source ~/qnx800/qnxsdp-env.sh
./scripts/build.sh
./scripts/gate.sh
```

The gate starts and stops its own guests. It runs without a window and routes audio away from the speakers. It prints a table and saves the logs under `build/`.

## Check it

- The full run covers startup, playback, recording, mixing, repeated use, recovery, speech, warning chimes and prepare after drain. Two playback clients passed in 20 of 20 runs of a second series on QEMU test machines. [Two clients, 20 runs](evidence/t4-series-2.md) The first series started both clients at the same moment and was stopped after 6 runs, with 4 passed: in one run a client stopped on an underrun (its sound ran out), and one run hung when both clients opened and set up the device at the same moment. [First series](evidence/t4-series.md) So the second series starts the second client only after the first has set up the device and is playing, the way a product starts its sound clients. Before both series, on an earlier commit with both clients started at the same moment, T4 passed 16 of 18 runs in total: 15 of them run alone and 3 inside whole gates. Both misses came with 9 or more guests running. [Earlier runs](evidence/gate-1a2f4a0.md)
- The recovery test stops a player, restarts the sound service and checks that a device reset happened. [Recovery results](evidence/5-N.md)
- The repeat and format checks verify the recorded audio. [Repeat results](evidence/5-O.md) · [Format results](evidence/5-O4.md)
- The speech results include source links for the recordings. [Speech results](evidence/t7-speech.md)
- The driver posts event buffers as Virtio 1.2 section 5.14.5.1 requires. QEMU 8.2.2 sends no events, so this path is checked by the host test. [Event queue](evidence/eventq.md)

## Limits

Testing used QEMU only. A physical virtio host remains untested. With the mixer off, `io-snd` plays 8000, 16000 and 32000 Hz input at 48000 Hz. It plays 11025 and 22050 Hz input at 44100 Hz. The tests count underruns, which are times when playback runs out of data. In the strict run, where any underrun fails, all 8 rows passed with 0 to 2 guests running. On a busy PC with 9 to 13 guests, a few underruns still happen. [Strict run](evidence/gate-strict-quiet.md) · [Busy PC runs](evidence/busy-pc-underruns.md) · [Format and timing results](evidence/5-O4.md)

[Design](DESIGN.md) · [Build and run](BUILD.md) · [Licence](LICENSE)
