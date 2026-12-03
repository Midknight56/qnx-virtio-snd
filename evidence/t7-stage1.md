PASS

# T7 stage 1 listening check

## Recording

John F. Kennedy, inaugural address, January 20, 1961. The clip is 11 seconds of mono speech at 16 kHz. It is in the public domain in the United States as a federal government work made as part of official duties.

* [Audio file](https://raw.githubusercontent.com/ggml-org/whisper.cpp/b0a11594aec50892a02cd8d129eee2dfe93a8bb8/samples/jfk.wav)
* [Recording and public domain notice](https://commons.wikimedia.org/wiki/File:JFK_inaugural_address.ogg)
* [National Archives transcript](https://www.archives.gov/milestone-documents/president-john-f-kennedys-inaugural-address)

`tests/target/t7_expected.txt` contains the expected text.

> And so, my fellow Americans, ask not what your country can do for you, ask what you can do for your country.

The scorer ignores case and punctuation. It keeps apostrophes inside words. It counts missing, extra and changed words. It divides by the number of expected words. The limit is 10%.

## Host test

```bash
make -C tests/host check-listen
```

The original placeholder returned this output.

```text
test_listen.c:5: 0 && "5-H listen pending"
make: *** [Makefile:19: check-listen] Error 1
```

The new tests returned this output before the scorer was added.

```text
ModuleNotFoundError: No module named 't7_wer'
make: *** [Makefile:19: check-listen] Error 1
```

The tests and the threshold checks returned this output with the scorer.

```text
Ran 5 tests
OK
WER 10.00% (limit 10%): PASS
WER 20.00% (limit 10%): FAIL
```

## Package lookup

The 8.0.5 extra index for x86_64 lists `whisper.cpp` version `0_git20260729-r0`. The core and extra indexes for 8.0.3 and 8.0.4 have no Whisper entry. [8.0.5 extra index](https://repo.oss.qnx.com/8.0.5/extra/x86_64/) · [8.0.3 extra index](https://repo.oss.qnx.com/8.0.3/extra/x86_64/)

The 8.0.5 archive lists these programs.

```text
parakeet-cli
parakeet-quantize
whisper-bench
whisper-cli
whisper-quantize
whisper-server
whisper-vad-speech-segments
```

The archive contains libraries and needs a separate model. This check uses `ggml-base.en.bin`. The script downloads and verifies the clip and model before copying them to the guest. [Model file](https://huggingface.co/ggerganov/whisper.cpp/blob/0b364b566045a405be7225ee1e415a073e04da77/ggml-base.en.bin)

## Guest run

These commands ran in WSL Ubuntu 24.04. The guest had four CPUs and 4 GB of memory. Its repository file listed 8.0.5 extra. The first package search had no cached index. Refreshing that index made the package visible.

```bash
qvm up qnx-virtio-snd-g7 --mem 4G --cpus 4
qvm ssh qnx-virtio-snd-g7 cat /etc/apk/repositories
qvm sudo qnx-virtio-snd-g7 apk --repositories-file /dev/null --repository https://repo.oss.qnx.com/8.0.5/extra update
qvm ssh qnx-virtio-snd-g7 apk search whisper
qvm sudo qnx-virtio-snd-g7 apk --repositories-file /dev/null --repository https://repo.oss.qnx.com/8.0.5/extra add whisper.cpp
qvm ssh qnx-virtio-snd-g7 apk info -L whisper.cpp
tests/target/t7.sh qnx-virtio-snd-g7
qvm down qnx-virtio-snd-g7
qvm list
```

```text
https://repo.oss.qnx.com/8.0.5/extra
whisper.cpp-0_git20260729-r0
(1/1) Installing whisper.cpp (0_git20260729-r0)
/system/bin/whisper-cli
Whisper wall time including SSH: 8.750 s
WER 0.00% (limit 10%): PASS
playback through the driver: not yet
No T7 guest scratch folders
qnx-virtio-snd-g7       inactive 22660
```

Whisper read the downloaded audio file on the guest. It wrote this transcript.

> And so my fellow Americans, ask not what your country can do for you, ask what you can do for your country.

The listening check passed. T7 still exits 1 until stage 2 supplies a recording of driver playback. The run used the repository package, so a build from source was unnecessary.
