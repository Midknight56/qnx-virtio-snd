#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

name=${1:-${VSND_VM:-}}
guest_lock
input=$(mktemp -d)
work=$input
trap guest_cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for hz in 440 660; do
    python3 tests/target/tone.py "$input/tone-$hz.wav" --rate 48000 --channels 2 \
        --format S32 --seconds 6 --frequency "$hz"
done

kill_player() {
    qvm ssh "$name" 'aplay -q --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/tone-660.wav </dev/null >/tmp/player.log 2>&1 & echo $! > /tmp/player.pid' ||
        return 1
    for ((i=0; i<30; ++i)); do
        if [[ -f $work/out.wav ]] && [[ $(stat -c %s "$work/out.wav") -gt 44 ]]; then
            break
        fi
        sleep 0.1
    done
    [[ -f $work/out.wav ]] && [[ $(stat -c %s "$work/out.wav") -gt 44 ]] || {
        echo 'FAIL: no sound reached the recording before the player kill'
        return 1
    }
    qvm ssh "$name" 'pid=$(cat /tmp/player.pid)
        case "$pid" in ""|*[!0-9]*) exit 1 ;; esac
        kill -KILL "$pid" || exit 1
        i=0
        while kill -0 "$pid" 2>/dev/null; do
            i=$((i + 1))
            test "$i" -lt 6 || exit 1
            sleep 1
        done' || return 1
    sleep 1
}

restart_sound() {
    stop_sound "$1" || return 1
    start_sound io_snd_virtio.conf
}

reset_device() {
    local status
    status=$(python3 tests/target/sound_status.py "$work/monitor") || return 1
    [[ $status == ready ]] || { echo 'FAIL: sound device was not ready'; return 1; }
    # Unmounting the card calls card_dll_destroy, which resets the device.
    qvm sudo "$name" 'umount /dev/snd/controlC0' || return 1
    status=$(python3 tests/target/sound_status.py "$work/monitor") || return 1
    [[ $status == reset ]] || { echo 'FAIL: sound device status did not clear'; return 1; }
    echo 'PASS: observed the sound device reset'
    restart_sound TERM
}

recovery_case() (
    local action=$1 prefix=0 size settings=()
    work=$(mktemp -d) || exit 1
    trap guest_cleanup EXIT
    if [[ $action == reset_device ]]; then
        settings=(-qmp "unix:$work/monitor,server=on,wait=off")
    fi
    audio_guest 48000 2 "${settings[@]}" || exit 1
    qvm put "$name" "$input/tone-440.wav" "$input/tone-660.wav" /tmp || exit 1
    "$@" || exit 1
    if [[ -s $work/out.wav ]]; then
        size=$(stat -c %s "$work/out.wav") || exit 1
        # The recording has a 44 byte header and four bytes per stereo frame.
        (( size >= 44 && (size - 44) % 4 == 0 )) || exit 1
        prefix=$(( (size - 44) / 4 ))
    fi
    timeout 25 qvm ssh "$name" \
        'aplay --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/tone-440.wav' ||
        exit 1
    guest_down
    python3 tests/target/wavcheck.py "$work/out.wav" --rate 48000 --channels 2 \
        --format S16 --frequency 440 --rms-min 0.255 --rms-max 0.263 \
        --lead-ms "$(awk -v frames="$prefix" 'BEGIN {printf "%.9f", frames / 48}')" \
        --frames "$((prefix + 288000))" --max-short 960 --silence-ms 1
)

failed=0
for action in kill_player restart_sound reset_device; do
    args=("$action")
    if [[ $action == restart_sound ]]; then
        args+=(KILL)
    fi
    if recovery_case "${args[@]}"; then
        echo "PASS: $action"
    else
        echo "FAIL: $action"
        failed=1
    fi
done
exit "$failed"
