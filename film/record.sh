#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -eo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
recordings=$(realpath -m -- "${1:?Provide a new temporary directory}")
mkdir -- "$recordings"
source ~/qnx800/qnxsdp-env.sh

work=$(mktemp -d -t vsnd-film-source.XXXXXXXX)
mkdir "$work/source"
cd "$work/source"
tar -C "$root" --exclude=__pycache__ -cf - conf scripts src tests tools | tar -xf -
chmod +x scripts/deploy.sh
source tests/target/guest.sh
cleanup() {
    for name in l1-sol-e-{1..3}; do
        "${QVM[@]}" down "$name" >/dev/null
    done
    rm -rf -- "$work"
}
exec 7>"${TMPDIR:-/tmp}/vsnd-film-l1-sol-e.lock"
flock -n 7 || { rm -rf -- "$work"; echo 'An audio film capture is already running' >&2; exit 1; }
for name in l1-sol-e-{1..3}; do
    if guest_active "$name"; then
        rm -rf -- "$work"
        echo "Guest already in use: $name" >&2
        exit 1
    fi
done
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
bash scripts/build.sh

echo 'Running the whole gate on fresh guests.'
if VSND_VM=l1-sol-e-3 bash scripts/gate.sh >"$recordings/gate.txt" 2>&1; then
    cp build/gate-*/*.log "$recordings/"
    echo 'All eight gate rows are GREEN.'
else
    cp build/gate-*/*.log "$recordings/"
    echo "The film requires eight GREEN rows. Gate records: $recordings" >&2
    exit 1
fi

echo 'Recording the first tone.'
(
    set -eu
    name=l1-sol-e-1
    guest_lock
    trap guest_down EXIT
    work=$recordings
    python3 tests/target/tone.py "$work/vsnd-440-s32.wav" --rate 48000 --channels 2 \
        --format S32 --seconds 6 --frequency 440
    audio_guest 48000 2
    "${QVM[@]}" sudo "$name" \
        'set -x; ls -1 /usr/lib/sndrv-ctrl-virtio_snd.so; slog2info | grep -Eo "vsnd: jacks=[0-9]+ streams=[0-9]+ chmaps=[0-9]+" | tail -1' \
        >"$work/load.log" 2>&1
    "${QVM[@]}" put "$name" "$work/vsnd-440-s32.wav" /tmp
    timeout 25 "${QVM[@]}" ssh "$name" \
        'set -x; aplay --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/vsnd-440-s32.wav' \
        >"$work/player.log" 2>&1
    guest_down
    python3 tests/target/wavcheck.py "$work/out.wav" --rate 48000 --channels 2 \
        --format S16 --frequency 440 --rms-min 0.255 --rms-max 0.263 --frames 288000 \
        --max-short 960 --silence-ms 1 >"$work/tone.log"
)

echo 'Recording two players, lower volume and mute.'
bash -x tools/check-mixer.sh l1-sol-e-2 "$recordings/mix" >"$recordings/mix.log" 2>&1
echo "Capture records: $recordings"
