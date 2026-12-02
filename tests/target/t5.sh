#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

long=0
if [[ ${1:-} == --long ]]; then
    long=1
    shift
    if powershell.exe -NoProfile -File 'D:\Projects\qnx-hackathon\tools\is-gaming.ps1'; then
        :
    elif [[ $? == 1 ]]; then
        echo 'Skipped the long case while gaming'
        exit 77
    else
        echo 'Could not check whether the PC is in use for gaming' >&2
        exit 1
    fi
fi

name=${1:-${VSND_VM:-}}
guest_lock
work=$(mktemp -d)
trap guest_cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

tone() {
    python3 tests/target/tone.py "$work/$1" --rate "$2" --channels "$3" \
        --format "$4" --seconds "$5" --frequency 440
}

check_wav() {
    local rate=$1 channels=$2 seconds=$3 max_short=$4
    python3 tests/target/wavcheck.py "$work/out.wav" --rate "$rate" --channels "$channels" \
        --format S16 --frequency 440 --rms-min 0.24 --rms-max 0.28 --frames "$((rate * seconds))" \
        --max-short "$max_short" --silence-ms 1
}

if (( long )); then
    tone minute.wav 48000 2 S32 60
    dd if="$work/minute.wav" of="$work/minute.raw" bs=1M skip=44 iflag=skip_bytes status=none
    audio_guest 48000 2
    "${QVM[@]}" put "$name" "$work/minute.raw" /tmp
    QVM_TIMEOUT=3900 "${QVM[@]}" ssh "$name" '
        repeat() {
            i=0
            while [ "$i" -lt 60 ]; do
                cat /tmp/minute.raw || return 1
                i=$((i + 1))
            done
        }
        repeat | aplay -q --fatal-errors -D hw:0,0 -t raw -f S32_LE -r48000 -c2 \
            --period-size=960 --buffer-size=3840
    '
    guest_down
    check_wav 48000 2 3600 960
    echo 'PASS: one hour of input and no playback underrun reported'
    exit 0
fi

direct_playback() {
    stop_sound TERM || return 1
    "${QVM[@]}" sudo "$name" 'cp /tmp/io_snd_virtio.conf /tmp/vsnd-direct.conf &&
        echo disable_sw_mixer=1 >> /tmp/vsnd-direct.conf' || return 1
    start_sound vsnd-direct.conf
}

audio_guest 48000 2
direct_playback
offer=$("${QVM[@]}" ssh "$name" 'aplay --dump-hw-params --fatal-errors -D hw:0,0 -t raw -f S32_LE -r48000 -c2 /dev/null' 2>&1)
guest_down

# 5 C4 lists these rates in the playback offer. Require all eight in the live offer as well.
rates=(8000 11025 16000 22050 32000 44100 48000 64000)
offered_rates=$(sed -n 's/^RATE: //p' <<< "$offer" | tr -cs '0-9' ' ')
for rate in "${rates[@]}"; do
    if [[ " $offered_rates " != *" $rate "* ]]; then
        echo "FAIL: $rate Hz is missing from the playback offer" >&2
        exit 1
    fi
done
printf 'Playback offer includes these rates in Hz: %s\n' "${rates[*]}"

matrix_case() (
    local rate=$1 channels=$2 format=$3 period=$(( $1 / 50 ))
    # Keep each recording in its own file so every case has its own frame count.
    work=$(mktemp -d) || exit 1
    trap guest_cleanup EXIT
    tone matrix.wav "$rate" "$channels" "$format" 2 || exit 1
    audio_guest "$rate" "$channels" || exit 1
    direct_playback || exit 1
    "${QVM[@]}" put "$name" "$work/matrix.wav" /tmp || exit 1
    timeout 25 "${QVM[@]}" ssh "$name" \
        "aplay --fatal-errors -D hw:0,0 --period-size=$period --buffer-size=$((4 * period)) /tmp/matrix.wav" ||
        exit 1
    guest_down
    check_wav "$rate" "$channels" 2 "$period"
)

failed=0
for rate in "${rates[@]}"; do
    for format in S16 S32; do
        for channels in 1 2; do
            printf 'Checking %s at %s Hz with %s channels\n' "$format" "$rate" "$channels"
            if ! matrix_case "$rate" "$channels" "$format"; then
                failed=$((failed + 1))
            fi
        done
    done
done

tone cycle.wav 48000 2 S32 0.16
audio_guest 48000 2
"${QVM[@]}" put "$name" "$work/cycle.wav" /tmp
QVM_TIMEOUT=900 "${QVM[@]}" ssh "$name" '
    i=0
    while [ "$i" -lt 1000 ]; do
        aplay -q --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/cycle.wav ||
            { echo "FAIL: playback cycle $((i + 1))"; exit 1; }
        i=$((i + 1))
    done
'
guest_down
echo 'PASS: 1000 open, play, stop and close cycles'
if (( failed )); then
    echo "FAIL: $failed of 32 format cases"
    exit 1
fi
echo 'PASS: all 32 format cases'
