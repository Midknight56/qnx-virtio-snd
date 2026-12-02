#!/bin/sh
set -eu

pcm=/dev/snd/pcmC0D0p
if [ ! -e "$pcm" ]; then
    printf 'FAIL: missing %s\n' "$pcm" >&2
    exit 1
fi
ls /dev/snd

wav=$(mktemp /tmp/check-5-C3.XXXXXX)
trap 'rm -f "$wav"' EXIT
python3 - "$wav" <<'PY'
import math
import struct
import sys
import wave

rate = 48000
with wave.open(sys.argv[1], 'wb') as output:
    output.setparams((2, 2, rate, 0, 'NONE', 'not compressed'))
    frames = bytearray()
    for frame in range(rate // 2):
        sample = round(1500 * math.sin(2 * math.pi * 440 * frame / rate))
        frames.extend(struct.pack('<hh', sample, sample))
    output.writeframes(frames)
PY

aplay --fatal-errors -D hw:0,0 -t wav "$wav"
printf 'PASS: aplay finished on %s\n' "$pcm"
