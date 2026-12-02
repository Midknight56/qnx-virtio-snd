#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

name=${1:?expected a fresh guest name}
guest_lock
work=$(mktemp -d)
cleanup() {
    guest_down
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

commit=$(git rev-parse HEAD 2>/dev/null || git.exe rev-parse HEAD)
dest=$work/sound
bash scripts/publish-shared.sh --scratch "$dest" "${commit%$'\r'}"
(cd "$dest" && sha256sum --check SHA256SUMS)
guest_up -- \
    -audiodev "wav,id=snd0,path=$work/out.wav,out.frequency=48000,out.channels=2,out.format=s16" \
    -device virtio-sound-pci,audiodev=snd0

driver=sndrv-ctrl-virtio_snd.so
"${QVM[@]}" put "$name" "$dest/x86_64/$driver" "$dest/x86_64/vsnd-info" "$dest/io_snd_virtio.conf" /tmp
"${QVM[@]}" sudo "$name" "slay -f io-snd 2>/dev/null || :
    cp /tmp/$driver /usr/lib/$driver && chmod 755 /usr/lib/$driver"
"${QVM[@]}" sudo "$name" 'io-snd -c /tmp/io_snd_virtio.conf </dev/null >/tmp/vsnd-start.log 2>&1'
"${QVM[@]}" sudo "$name" 'waitfor /dev/snd/controlC0 5'
"${QVM[@]}" ssh "$name" 'chmod 755 /tmp/vsnd-info && /tmp/vsnd-info'
"${QVM[@]}" get "$name" "/usr/lib/$driver" "$work"
"${QVM[@]}" get "$name" /tmp/io_snd_virtio.conf "$work"
"${QVM[@]}" get "$name" /tmp/vsnd-info "$work"
cmp "$dest/x86_64/$driver" "$work/$driver"
cmp "$dest/io_snd_virtio.conf" "$work/io_snd_virtio.conf"
cmp "$dest/x86_64/vsnd-info" "$work/vsnd-info"

python3 tests/target/tone.py "$work/tone.wav" --rate 48000 --channels 2 \
    --format S32 --seconds 6 --frequency 440
"${QVM[@]}" put "$name" "$work/tone.wav" /tmp
timeout 25 "${QVM[@]}" ssh "$name" \
    'aplay --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/tone.wav'
guest_down
python3 tests/target/wavcheck.py "$work/out.wav" --rate 48000 --channels 2 \
    --format S16 --frequency 440 --rms-min 0.255 --rms-max 0.263 --frames 288000 \
    --max-short 960 --silence-ms 1
echo 'PASS: fresh guest loaded and played through the scratch copy'
