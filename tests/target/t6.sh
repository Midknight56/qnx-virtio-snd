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

sound_process_id() {
    "${QVM[@]}" sudo "$name" 'pidin -p io-snd ar' |
        awk '$1 ~ /^[0-9]+$/ && $2 ~ /(^|\/)io-snd$/ { print $1 }'
}

kill_player() {
    local sound_pid
    sound_pid=$(sound_process_id) || return 1
    [[ $sound_pid =~ ^[0-9]+$ ]] || {
        echo 'FAIL: expected one sound service process before the player kill'
        return 1
    }
    "${QVM[@]}" ssh "$name" 'aplay -q --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/tone-660.wav </dev/null >/tmp/player.log 2>&1 & echo $! > /tmp/player.pid' ||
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
    "${QVM[@]}" ssh "$name" 'pid=$(cat /tmp/player.pid)
        case "$pid" in ""|*[!0-9]*) exit 1 ;; esac
        kill -KILL "$pid" || exit 1
        i=0
        while kill -0 "$pid" 2>/dev/null; do
            i=$((i + 1))
            test "$i" -lt 6 || exit 1
            sleep 1
        done' || return 1
    sleep 1
    [[ $(sound_process_id) == "$sound_pid" ]] || {
        echo 'FAIL: sound service process changed after the player kill'
        return 1
    }
}

recorded_prefix() {
    # The recorder can still hold samples from the killed player in memory.
    # Match its tone in the closed recording to find the actual boundary.
    python3 - "$work/out.wav" "$input/tone-660.wav" <<'PY'
import struct
import sys
import wave


def frames(path, width, layout):
    with wave.open(path, "rb") as wav:
        if (wav.getframerate(), wav.getnchannels(), wav.getsampwidth()) != (48000, 2, width):
            raise SystemExit("FAIL: unexpected recovery recording format")
        return struct.iter_unpack(layout, wav.readframes(wav.getnframes()))


recorded = frames(sys.argv[1], 2, "<hh")
marker = frames(sys.argv[2], 4, "<ii")
for offset, (actual, expected) in enumerate(zip(recorded, marker)):
    if any(abs(sample - (reference >> 16)) > 1 for sample, reference in zip(actual, expected)):
        if offset < 48:
            raise SystemExit("FAIL: missing tone from the killed player")
        print(offset)
        break
else:
    raise SystemExit("FAIL: no transition to the replacement player")
PY
}

restart_sound() {
    stop_sound "$1" || return 1
    start_sound io_snd_virtio.conf
}

latest_sound_init() {
    "${QVM[@]}" sudo "$name" 'slog2info' |
        awk '/vsnd: jacks=0 streams=2 chmaps=0[[:space:]]*$/ { last = $0 }
            END { if (last == "") exit 1; print last }'
}

reset_device() {
    local status before after
    before=$(latest_sound_init) || { echo 'FAIL: missing initial driver log'; return 1; }
    status=$(python3 tests/target/sound_status.py "$work/monitor") || return 1
    [[ $status == ready ]] || { echo 'FAIL: sound device was not ready'; return 1; }
    # Unmounting the card calls card_dll_destroy, which resets the device.
    "${QVM[@]}" sudo "$name" 'umount /dev/snd/controlC0' || return 1
    status=$(python3 tests/target/sound_status.py "$work/monitor") || return 1
    [[ $status == reset ]] || { echo 'FAIL: sound device status did not clear'; return 1; }
    echo 'PASS: observed the sound device reset'
    restart_sound TERM || return 1
    after=$(latest_sound_init) || { echo 'FAIL: missing driver log after reset'; return 1; }
    [[ $after != "$before" ]] || { echo 'FAIL: driver did not log a new init after reset'; return 1; }
    echo 'PASS: guest logged a new vsnd: jacks=0 streams=2 chmaps=0 after reset'
}

recovery_case() (
    local action=$1 prefix=0 settings=()
    work=$(mktemp -d) || exit 1
    trap guest_cleanup EXIT
    if [[ $action == reset_device ]]; then
        settings=(-qmp "unix:$work/monitor,server=on,wait=off")
    fi
    audio_guest 48000 2 "${settings[@]}" || exit 1
    "${QVM[@]}" put "$name" "$input/tone-440.wav" "$input/tone-660.wav" /tmp || exit 1
    "$@" || exit 1
    timeout 25 "${QVM[@]}" ssh "$name" \
        'aplay --fatal-errors -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/tone-440.wav' ||
        exit 1
    guest_down
    if [[ $action == kill_player ]]; then
        prefix=$(recorded_prefix) || exit 1
    fi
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
