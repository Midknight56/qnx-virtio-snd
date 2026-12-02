#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

name=${1:-${VSND_VM:-}}
guest_lock
work=$(mktemp -d)
trap guest_cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

python3 tests/target/tone.py "$work/vsnd-440-s32.wav" --rate 48000 --channels 2 \
    --format S32 --seconds 6 --frequency 440
audio_guest 48000 2
"${QVM[@]}" put "$name" "$work/vsnd-440-s32.wav" /tmp
timeout 25 "${QVM[@]}" ssh "$name" \
    'aplay --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/vsnd-440-s32.wav'
guest_down
python3 tests/target/wavcheck.py "$work/out.wav" --rate 48000 --channels 2 \
    --format S16 --frequency 440 --rms-min 0.255 --rms-max 0.263 --frames 288000 \
    --max-short 960 --silence-ms 1
