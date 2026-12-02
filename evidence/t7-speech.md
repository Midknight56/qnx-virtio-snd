# T7 speech check and driver handoff

## Recordings

The first clip is from John F. Kennedy's inaugural address. It is in the United States public domain as a federal government work. The whole sample is used. [Audio file](https://raw.githubusercontent.com/ggml-org/whisper.cpp/b0a11594aec50892a02cd8d129eee2dfe93a8bb8/samples/jfk.wav) · [Public domain notice](https://commons.wikimedia.org/wiki/File:JFK_inaugural_address.ogg)

The second is Jim Cadwell reading William Blake's *A Poison Tree*. It is track 16 in LibriVox Short Poetry Collection 002. LibriVox marks the recording as public domain in the United States. The test skips the introduction and plays from 9.35 seconds to the end. [Catalog and public domain notice](https://librivox.org/short-poetry-collection-002/) · [Audio file](https://archive.org/download/shortpoetry_002_librivox/poison_tree_wb_jc_64kb.mp3) · [Poem text](https://www.gutenberg.org/ebooks/1934)

The two expected text files define what counts as a match. The scorer folds case, ignores punctuation and keeps apostrophes inside words. It counts missing, extra and changed words. It divides by the number of expected words. Both scores must be at most 10%.

## Run the checks

```bash
make -C tests/host check-listen
source ~/qnx800/qnxsdp-env.sh
scripts/build.sh
bash tests/target/t7_test_publish.sh
```

T7 takes the name of an active guest started with `qvm up <guest> --sound`. Deploy the driver first. The host needs FFmpeg. The guest uses the Whisper speech package. T7 installs it from the extra repository if needed. Run T7 on a guest reserved for the check so the waveform contains only its own audio.

T7 plays 32 bit stereo audio at 48 kHz through `hw:0,0`. It pads the last playback block with silence. It records each clip from a separate range in the QEMU waveform file. It checks for new frames and a signal, then sends the recorded audio to the guest for transcription. It keeps input and capture files under the ignored `tests/target/t7-work/` folder.

Run the scratch load check after T2 passes. Use a name reserved for the test. It boots a fresh guest and stops it on exit.

```bash
bash tests/target/t2.sh <guest>
bash tests/target/t7_test_shared_load.sh <guest>
```

The publisher takes the full commit ID of the tested checkout. The caller supplies the build files from that checkout. The checksum file lists the driver and status tool for each architecture, the config and the commit ID.

```bash
bash scripts/publish-shared.sh --scratch <directory> <tested-commit>
bash scripts/publish-shared.sh --shared <tested-commit>
```

The shared command is for the lane lead's release. The scratch check uses its own folder.

## Before the change

```text
ModuleNotFoundError: No module named 't7_record'
WER 0.00% (limit 10%): PASS
playback through the driver: not yet
bash: scripts/publish-shared.sh: No such file or directory
```

The old guest run returned 1 after transcribing the downloaded sample.

The first recording of the poem left out lines. It scored 28.71%. A later run recorded the whole poem, but the player stayed open after the audio. That input ended partway through a playback block. The final run uses the complete poem and pads the final block. The expected words and score limit stayed fixed.

## After the change

The host scorer passed five tests. The capture reader passed seven tests. The build produced the driver and status tool for both architectures. T2 passed its 440 Hz checks.

The gate's speech entry booted a clean guest and returned zero. It captured both clips from the waveform file.

```text
Captured 505845 stereo frames at 44100 Hz
JFK recording: WER 0.00% (limit 10%): PASS
Captured 1717248 stereo frames at 44100 Hz
A Poison Tree recording: WER 0.99% (limit 10%): PASS
```

The scratch check matched all six hashes. It matched the installed driver, config and tool against the scratch files on the host. The fresh guest reported `vsnd-info 0.1` and played the 440 Hz tone through that copy. This tested the x86_64 binaries. The aarch64le binaries were built and checked by hash.
