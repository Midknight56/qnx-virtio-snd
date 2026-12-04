summary: Build the Virtio Sound Driver and check playback, capture and mixing in a QEMU guest.
id: sound-for-qnx-in-qemu-in-10-minutes
categories: qnx, audio
tags: beginner, audio, virtio, drivers
status: Published
published: 2026-12-02
authors: Adrian Ferguson

# Sound for QNX in QEMU in 10 minutes

## Build the driver

Duration: 02:00

The Virtio Sound Driver is a QNX 8.0 driver for QEMU's virtio sound device. It gives apps a way to play and record sound through that device.

Set up Ubuntu, the QNX Software Development Platform (SDP) and the stock QNX 8.0 quick start image as shown in [Build and run](../../BUILD.md). Set `QVM_IMG` if your image is outside the default folder, `~/qsti/qemu/output`. For capture, install the Ubuntu packages `pulseaudio` and `pulseaudio-utils` on the host. Start in a fresh clone of this repo. Use the same Bash shell for all steps.

```bash
source ~/qnx800/qnxsdp-env.sh
bash scripts/build.sh
```

```text
built build/x86_64/sndrv-ctrl-virtio_snd.so and build/x86_64/vsnd-info
built build/aarch64le/sndrv-ctrl-virtio_snd.so and build/aarch64le/vsnd-info
```

The guest in this lab uses the files in `build/x86_64`. The first file is the driver. The second shows what the driver is ready to play.

## Start a guest with a sound device

Duration: 01:30

[The guest tool](../../tools/qvm) starts QEMU with a fresh guest disk based on the stock image and no window. The sound device saves a WAV recording in a temporary folder. Pick unused guest names if you share this host.

```bash
play_vm=${SOUND_PLAY_VM:-sound-lab-1}
capture_vm=${SOUND_CAPTURE_VM:-sound-lab-2}
mix_vm=${SOUND_MIX_VM:-sound-lab-3}
takes=$(mktemp -d)
source tests/target/guest.sh
name=$play_vm
guest_lock && guest_up -- \
    -audiodev "wav,id=snd0,path=$takes/playback.wav,out.frequency=48000,out.channels=2,out.format=s16" \
    -device virtio-sound-pci,audiodev=snd0 &&
    bash tools/qvm ssh "$play_vm" 'echo Guest is ready'
```

```text
Guest is ready
```

The reply shows that you can send commands to the guest. If you stop before finishing playback, run `bash tools/qvm down "$play_vm"` to stop this guest.

## Load the driver with its config

Duration: 01:00

[The install script](../../scripts/deploy.sh) copies the driver and its [sound config](../../conf/io_snd_virtio.conf) to the guest. It starts the sound service with that config. Check for the control file that apps use to find the sound card.

```bash
bash scripts/deploy.sh "$play_vm"
bash tools/qvm ssh "$play_vm" 'test -e /dev/snd/controlC0 && echo Sound control file is present'
```

```text
Sound control file is present
```

## Check what the driver offers

Duration: 01:00

Copy the status program and run it in the guest.

```bash
bash tools/qvm put "$play_vm" build/x86_64/vsnd-info /tmp
bash tools/qvm ssh "$play_vm" /tmp/vsnd-info
```

```text
vsnd-info 0.1 playback device=0 channels=1..2 rates=8000..192000 rate_mask=0x1fef format_mask=0x404 clients=0 slots=64
```

Read `channels=1..2` as mono or stereo. The rates give the range of samples per second. `clients=0` means no app has opened the player yet.

## Play a tone and check the file

Duration: 01:30

Make a 440 Hz tone, a wave that repeats 440 times a second. Play it through device `hw:0,0`. Stop the guest so the WAV file is complete. Check the pitch and level from the file with [the wave check](../../tests/target/wavcheck.py).

```bash
python3 tests/target/tone.py "$takes/tone.wav" --rate 48000 --channels 2 \
    --format S32 --seconds 6 --frequency 440
bash tools/qvm put "$play_vm" "$takes/tone.wav" /tmp
bash tools/qvm ssh "$play_vm" \
    'aplay --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/tone.wav'
bash tools/qvm down "$play_vm"
python3 tests/target/wavcheck.py "$takes/playback.wav" --rate 48000 --channels 2 \
    --format S16 --frequency 440 --rms-min 0.255 --rms-max 0.263 --frames 288000 \
    --max-short 960 --silence-ms 1
```

```text
PASS format: 48000 Hz, 2 channels, 16 bits (expected 48000 Hz, 2 channels, S16)
PASS frequency: 440.000000, 440.000000 Hz (expected 440 ± 1 Hz)
PASS RMS: 0.258947, 0.258947 (expected 0.255 to 0.263)
PASS silence: 0.020833, 0.020833 ms (limit under 1 ms)
PASS frames: 287900 of 288000 (+100 short, allowed 0 to 960)
```

The tone should be at 440 Hz in both channels. RMS measures the sound level. The check also tests that the file contains nearly all of the samples and has no long silent gap.

## Record from the device

Duration: 01:30

Run [the capture check](../../tests/target/t3.sh). It starts a fresh guest, feeds a 440 Hz tone through a private audio service on the host, and runs `arecord` on device `hw:0,1` inside the guest. It copies the captured WAV back, checks the file and stops the guest.

```bash
bash tests/target/t3.sh "$capture_vm"
```

```text
Capture safety waits: 0 (limit 30)
PASS format: 48000 Hz, 2 channels, 16 bits (expected 48000 Hz, 2 channels, S16)
PASS frequency: 440.066700, 440.066700 Hz (expected 440 ± 1 Hz)
PASS RMS: 0.176780, 0.176780 (expected 0.17 to 0.18)
PASS silence: 0.020833, 0.020833 ms (limit under 1 ms)
PASS frames: 288000 of 288000 (+0 short, allowed 0 to 0)
```

Check that both channels match the input pitch and that the full sample count arrived. This proves sound travelled into the guest through the driver.

## Run two players at once

Duration: 01:30

Run [the mixer check](../../tools/check-mixer.sh). It starts a new guest and runs two `aplay` commands together, one at 440 Hz and one at 660 Hz. It starts the second only after the status tool shows the first as a client with sound submitted, the way a product starts its sound clients; starting both at the same moment could hang in our tests ([T4 series 1](../../evidence/t4-series.md)). It uses the driver's shared playback route, `pcmPreferredp`. It also lowers the volume and mutes the output while both players run.

```bash
bash tools/check-mixer.sh "$mix_vm" "$takes/mix"
```

```text
vsnd-info 0.1 playback device=0 channels=1..2 rates=8000..192000 rate_mask=0x1fef format_mask=0x404 clients=0 slots=64
vsnd-info 0.1 playback device=0 channels=1..2 rates=8000..192000 rate_mask=0x1fef format_mask=0x404 clients=2 slots=64
vsnd-info 0.1 playback device=0 channels=1..2 rates=8000..192000 rate_mask=0x1fef format_mask=0x404 clients=0 slots=64
PASS both tones
PASS lower volume
PASS mute
```

Look for the client count to go from zero to two and back to zero. All three checks should pass. The script stops the guest. The host files are `$takes/playback.wav` and `$takes/mix/out.wav`.
