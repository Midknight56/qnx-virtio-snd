# T4 run 4 study

Started 3 Dec 2026 after T4 series run 4 stopped with exit code 124. Every step ran on its own guest,
qnx-virtio-snd-g52, outside the timing lock, with the same sound device as T4 (a wav file output in QEMU).

An earlier version of this file said the hang came from a lock held across a wait in our driver. That was wrong.

A later study found every driver thread idle each time the hang was sampled; the cause of the hang is still open. It happens when two players open and configure the same playback device at the same moment, which the first T4 did on purpose. The new series starts the second player after the first has configured, which is how a product would start its sound clients.

## How the study ran

Each study repeated the start of T4 on one guest: two `aplay --fatal-errors` players started at the same moment on
`pcmPreferredp` (960 frame period, 3840 frame buffer), then the driver status read (`vsnd-info`) 2 s later. A status
read that took more than 10 s counted as a hang.

| Study | Start | Commit | Active guests | First hang |
| --- | --- | --- | ---: | --- |
| 1 | 3:43 PM | c448d0f | 7 | repeat 5 (repeats 5 to 20 all hung) |
| 2 | 4:10 PM | c448d0f | 2 | repeat 4 |
| 3 | 4:37 PM | 8f75256 | 3 | repeat 7 |
| 4 | 5:04 PM | 8f75256 | 3 | repeat 19 |

In study 1, repeat 1 also had one player exit 1, the same shape as T4 run 2.
At each hang the driver's own threads were checked: all were idle, waiting for work.
