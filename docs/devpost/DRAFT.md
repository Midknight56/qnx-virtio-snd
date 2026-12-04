# Virtio Sound Driver

A sound driver for QNX guests on QEMU. Apps play, record and share sound through the standard QNX sound service.
<!-- 112 characters -->

## Judging criteria at a glance

**Technological Implementation.** The driver plays and records through QEMU's virtio sound device and loads as a normal QNX sound card. In the strict timing run, where any underrun fails the test, all 1000 open, play, stop and close cycles passed. [Check it](../../evidence/gate-strict-quiet.md)

**Design.** The driver serves the virtio sound device, the sound device made for virtual machines that hypervisor and QEMU guests use. It needs no emulated sound chip or codec, and it is in the same virtio family as the network and random number devices the guest already uses. One config file loads the card, and standard players and recorders use it unchanged. The card offers 2 streams, one to play and one to record, and it comes back after a test kills a player, restarts the sound service or resets the device. [Check it](../../evidence/5-N.md)

**Potential Impact.** The user is a QNX cluster or infotainment software lead who tests car sound in a QEMU guest before the hardware is ready, as QNX itself advises. QNX software runs in more than 275 million vehicles, a count made by Counterpoint Research. In the SDP quick start guest in QEMU, chimes, warnings and voice prompts now play and record. [Check it](../../evidence/problem-size.md)

**Innovation & AI Creativity.** A speech model on the guest checks the sound path end to end. The test plays real speech through the driver, records it and counts the words that survived. The worst word error rate was 0.99%. [Check it](../../evidence/t7-speech.md)

## In short

QNX advises teams to "decouple software under development from the embedded system target hardware". [Source quote](../../evidence/problem-size.md) Virtio Sound Driver is a QNX 8.0 driver for the virtio sound device, the sound device made for virtual machines. Apps play and record through the QNX sound service with no change.

[Watch the film](../../evidence/film/virtio-sound.mp4)

## What it does

The driver joins the QNX sound service as one card. It plays and records sound, and two programs can play at once with volume and mute. A small status tool shows the card, its streams and how many periods each client played. [Status tool](../../tools/vsnd-info.c) [Config](../../conf/io_snd_virtio.conf)

The card comes back on its own when a test kills a player or restarts the sound service. When the device resets, the driver stops capture, resets the device and starts clean. [Recovery results](../../evidence/5-N.md)

## How it was built

The driver speaks the virtio sound messages from the published virtio spec over four queues. It keeps a ring of periods in flight and queues each period only after the app has filled it, so a stream end never plays stale sound. [Driver](../../src/qnx/card.c) [Design notes](../../DESIGN.md)

One test script starts a fresh guest, then checks startup, playback, recording, mixing, repeated use, recovery and speech. It saves a table of results each run. The latest whole run on QEMU test machines passed all 11 rows from a fresh boot, with 0 underruns in 1000 playback cycles. [Full test run](../../evidence/gate-8c007f3.md) Two playback clients: a second series passed 20 of 20 runs, with the second client started only after the first had set up the device and was playing; the first series started both at the same moment and was stopped after 6 runs with 4 passed. [T4 series 2](../../evidence/t4-series-2.md) [T4 series 1](../../evidence/t4-series.md)

## Challenges

Playback could hang when the driver queued periods the app had not filled yet. The fix queues only filled periods and keeps a spare slot in the ring. The hang went from 3 in 12 takes to 0 in 12, in each of two batches. [Hang results](../../evidence/5-O.md)

Unloading the card first stopped in the capture cleanup, so the device never reset. Splitting the cleanup into stop, reset and free fixed it. [Recovery results](../../evidence/5-N.md)

The end of a playback was cut off, because the driver sent STOP as soon as the app drained. An empty drain now keeps the output active for a 40 ms guard, and a drop still stops at once. On a QEMU test machine, the T2 tone went from 287,561 to 288,000 of 288,000 frames. [End of playback results](../../evidence/5-V.md)

Testing used QEMU only. A physical virtio host remains untested. [Project limits](../../README.md#limits)

## What we learned

A short silence in a recording is not always lost sound. A gap we first blamed on the mixer was the player padding its last period with zeros. [Mixer results](../../evidence/5-K.md) Counting played periods in the driver later showed that blocks lost after an underrun never reached the driver. [Playback counters](../../evidence/5-Q.md)

## What is next

We would test the driver on another virtio host and add jack and channel map reports for multi speaker cars.

## Built with

- QNX
- C
- QEMU
- whisper.cpp

## Codelab

Sound for QNX in QEMU in 10 minutes [`codelab/sound-for-qnx-in-qemu-in-10-minutes/sound-for-qnx-in-qemu-in-10-minutes.md`](../../codelab/sound-for-qnx-in-qemu-in-10-minutes/sound-for-qnx-in-qemu-in-10-minutes.md)

## Video guide

- 0:00 A car warning cuts in while other sound plays.
- 0:10 The seatbelt chime stops when the warning starts.
- 0:12 Both chimes play through the same sound device.
- 0:14 Another user cannot open playback directly.
- 0:18 The driver loads on a fresh boot. Hear its first tone.
- 0:28 The driver records a tone from the sound device.
- 0:36 The driver plays two tones together, lowers the volume and mutes both.
- 0:45 Sound comes back after the test stops the player, restarts the service and resets the device.
- 1:09 The test checks the recorded words, then plays the recording back.
- 1:40 All eleven checks passed in a fresh run.
