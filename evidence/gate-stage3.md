# Stage 3 gate

The source base was `ba1cb53` on `piece/5-G3`. The driver and status tool built
for x86_64 and aarch64le. The standard gate used fresh guests under
`qnx-virtio-snd-g2`. The active guest count is a snapshot taken before each row.
The capture duration is the requested length of the audio file.

## Separate checks

* T3 recorded 288000 frames at 440 Hz. The driver logged zero safety waits.
  The limit was 30.
* T4 found both tones, lower volume and mute in one recording. The driver
  reported 0, 2 and 0 clients.
* The explicit hour check used `qnx-virtio-snd-g3`. The gaming check returned 0.
  There were 12 active guests at the start. The player reported a fatal
  underrun and exited 1. The hour check did not complete.

[Failing test output](../tests/target/stage3-before.txt)
[Passing test output](../tests/target/stage3-after.txt)

## Run

Capture needs PulseAudio, `pactl` and `pacat` in WSL. For an extracted
Ubuntu PulseAudio package with its libraries, set `VSND_PULSE_ROOT` to the
extraction directory. The capture test starts a private server. Both sinks
discard audio. Playback checks write their audio to files.

This run extracted three packages from the Ubuntu Noble archive into WSL
scratch space. They were `pulseaudio` (884 kB), `libtdb1` (46.8 kB) and
`libsoxr0` (80.0 kB).

```bash
source ~/qnx800/qnxsdp-env.sh
bash scripts/build.sh
VSND_VM=qnx-virtio-snd-g2 bash scripts/gate.sh
bash tests/target/t5.sh --long qnx-virtio-snd-g3
```

## Full gate

| Test | Checks | Result | Active guests at start |
| --- | --- | --- | ---: |
| S0 | Fresh boot and counts | GREEN (vsnd: jacks=0 streams=2 chmaps=0) | 10 |
| T1 | Core and fake device | GREEN | 13 |
| T2 | 440 Hz playback | GREEN | 13 |
| T3 | Six seconds of 440 Hz capture | GREEN. Capture safety waits: 0 (limit 30) | 9 |
| T4 | Two playback clients, volume and mute | GREEN | 12 |
| T5 | Format matrix and repeated use | RED (exit 124) | 10 |
| T6 | Recovery | RED (exit 1). player kill RED until 5 K merges, sound restart GREEN, device reset RED | 10 |
| T7 | Speech check | RED (exit 124) | 7 |

Gate exit status 1.

T5 attempted all 32 format cases. Its repeated playback command reached the
test time limit and returned 124 before the script printed its totals.
T7 saved the first transcript. It reached the time limit before saving the
second recording.
