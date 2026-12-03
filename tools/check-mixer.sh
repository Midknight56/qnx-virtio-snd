#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
source tests/target/guest.sh
name=${1:?usage: bash tools/check-mixer.sh guest-name output-directory}
work=$(realpath -m "${2:?supply a new output directory}")
mkdir "$work"

for hz in 440 660; do
    python3 tests/target/tone.py "$work/vsnd-$hz.wav" --rate 48000 --channels 2 \
        --format S32 --seconds 8 --frequency "$hz"
done

if guest_active "$name"; then
    echo "guest already running: $name" >&2
    exit 1
fi
trap '"${QVM[@]}" down "$name" >/dev/null 2>&1' EXIT
while ! "${QVM[@]}" up "$name" -- \
    -audiodev "wav,id=snd0,path=$work/out.wav,out.frequency=48000,out.channels=2,out.format=s16" \
    -device virtio-sound-pci,audiodev=snd0 >"$work/boot.log" 2>&1; do
    grep -qi limit "$work/boot.log" || exit 1
    sleep 60
done
bash scripts/deploy.sh "$name" >"$work/deploy.log" 2>&1
"${QVM[@]}" put "$name" build/x86_64/vsnd-info "$work/vsnd-440.wav" "$work/vsnd-660.wav" /tmp
status() {
    local result
    result=$("${QVM[@]}" ssh "$name" /tmp/vsnd-info) || return
    [[ $result == *"clients=$1 "* ]] || return 1
    printf '%s\n' "$result" | tee -a "$work/status.log"
}
if ! status 0; then
    echo "FAIL idle driver status missing"
    exit 1
fi
grep -Fq "channels=1..2 rates=8000..192000 rate_mask=0x1fef format_mask=0x404 " "$work/status.log"
"${QVM[@]}" ssh "$name" 'test -e /dev/snd/virtio_mix'
guest=$(cat <<'GUEST'
set -u
aplay -q --fatal-errors -D pcmPreferredp --period-size=960 --buffer-size=3840 /tmp/vsnd-440.wav &
first=$!
# Start the second player only after the first has configured and is playing, as a product starts its sound clients.
ready=0
for step in $(seq 1 300); do
    info=$(/tmp/vsnd-info 2>/dev/null)
    case $info in *'clients=1 '*) case $info in *' submitted=0 '*) ;; *' submitted='*) ready=1; break ;; esac ;; esac
done
if [ "$ready" != 1 ]; then
    echo "FAIL first player did not start within 300 status reads"
    kill "$first" 2>/dev/null
    exit 1
fi
aplay -q --fatal-errors -D pcmPreferredp --period-size=960 --buffer-size=3840 /tmp/vsnd-660.wav &
second=$!
result=0
wait "$first" || result=1
wait "$second" || result=1
exit "$result"
GUEST
)
timeout 25 "${QVM[@]}" ssh "$name" "$guest" &
players=$!
sleep 2
status 2
"${QVM[@]}" sudo "$name" 'amixer -q -c 0 cset "name=PCM Mixer Playback Volume" 480,480'
sleep 2
"${QVM[@]}" sudo "$name" 'amixer -q -c 0 cset "name=PCM Mixer Playback Switch" off'
wait "$players"
status 0
"${QVM[@]}" down "$name" >/dev/null 2>&1
trap - EXIT
python3 tools/check-mix.py "$work/out.wav"
