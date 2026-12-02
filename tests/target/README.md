# Sound checks

Run the host tests from the repository root.

```bash
make -C tests/host check-target
```

Generate a tone and check its WAV file.

```bash
python3 tests/target/tone.py tone.wav --rate 48000 --channels 2 --format S16 --seconds 2 --frequency 440
python3 tests/target/wavcheck.py tone.wav --rate 48000 --channels 2 --format S16 --frequency 440 --rms-min 0.24 --rms-max 0.28 --frames 96000
```

The checker reports five results and exits with status 1 if any fail.
It tests each channel for frequency, RMS (signal level as a fraction of full scale), and silence.
Silence is a run of zero samples. Its default limit is under 1 ms.
Use `--lead-ms` and `--tail-ms` to omit the ends from these three tests.
The frame count covers the whole file. The file can have up to 960 fewer frames than expected (`--max-short`): QEMU's WAV backend loses the end of a take when it stops, 78 to 495 frames in 5 runs with a Linux guest.

Run `bash probes/5-C2/run.sh` for the Linux recording.
Use `probes/5-C2/work/out.wav` in place of `tone.wav` in the checker command.

The saved host runs are [before.txt](before.txt) and [after.txt](after.txt).
The saved recording checks are in [qemu-check.txt](qemu-check.txt).
The gate table is in [gate-after.txt](gate-after.txt).
