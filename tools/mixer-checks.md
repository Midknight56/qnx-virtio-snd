# Mixer checks

The device offers audio streams and has no mixer controls. The guest software mixer already exposes playback volume and mute. The recording below verifies both controls. The status tool reads the playback offer registered by the driver and the number of playback slots in use through the sound control device.

## Before

```text
test_mixer.c:5: 0 && "5-F mixer pending"
test_mixer.c:53:10: fatal error: ../../src/qnx/mixer.c: No such file or directory
Mixing and two client playback check pending
vsnd-info 0.1: see the vsnd counts in slog2info
FAIL idle driver status missing
```

## After

```bash
make -B -C tests/host check-mixer
source ~/qnx800/qnxsdp-env.sh
bash scripts/build.sh
bash tools/check-mixer.sh qnx-virtio-snd-g7 /tmp/vsnd-mixer-check
```

Use a fresh output directory for each run.

```text
PASS mixer route and live playback offer
vsnd-info 0.1 playback device=0 channels=1..2 rates=8000..192000 rate_mask=0x1fef format_mask=0x404 clients=0 slots=64
vsnd-info 0.1 playback device=0 channels=1..2 rates=8000..192000 rate_mask=0x1fef format_mask=0x404 clients=2 slots=64
vsnd-info 0.1 playback device=0 channels=1..2 rates=8000..192000 rate_mask=0x1fef format_mask=0x404 clients=0 slots=64
PASS both tones
PASS lower volume
PASS mute
```

The driver offer matched the 5 C4 device offer after the playback filter for sample formats, rates and channels. Both clients kept playing while the status tool queried the card. The recording check also rejected a file with only 440 Hz.

The full gate passed S0 and T1. Its T4 entry still points to the pending script. The standalone guest check above is the T4 result for this package.
