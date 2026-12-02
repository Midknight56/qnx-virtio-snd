#!/usr/bin/env bash

ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd) || return 1
QVM=(bash "$ROOT/tools/qvm")

guest_active() {
    "${QVM[@]}" list | awk -v name="$1" '
        $1 == name && $2 == "active" { active = 1 }
        END { exit !active }
    '
}

guest_count() {
    local listing
    listing=$("${QVM[@]}" list) || return 1
    awk '$2 == "active" { count++ } END { print count + 0 }' <<< "$listing"
}

guest_lock() {
    if [[ ! $name =~ ^[a-z0-9][a-z0-9-]{0,30}$ ]]; then
        echo 'Expected a guest name as an argument or in VSND_VM' >&2
        return 2
    fi
    exec 8>"${TMPDIR:-/tmp}/vsnd-gate-$name.lock"
    flock -n 8 || { echo "Guest reserved: $name" >&2; return 1; }
    if guest_active "$name"; then
        echo "Guest already in use: $name" >&2
        return 1
    fi
}

guest_up() {
    local output
    while ! output=$("${QVM[@]}" up "$name" "$@" 2>&1); do
        case "$output" in
            *'limit reached:'*|*' MB free '*) sleep 60 ;;
            *)
                if guest_active "$name" &&
                    [[ $output != *'is already up'* ]]; then
                    "${QVM[@]}" down "$name" >/dev/null
                fi
                printf '%s\n' 'Could not start a fresh guest' >&2
                return 1
                ;;
        esac
    done
    guest_started=1
}

guest_down() {
    if [[ ${guest_started:-0} == 1 ]]; then
        "${QVM[@]}" down "$name" >/dev/null
        guest_started=0
    fi
}

audio_guest() {
    local rate=$1 channels=$2
    shift 2
    guest_up -- \
        -audiodev "wav,id=snd0,path=$work/out.wav,out.frequency=$rate,out.channels=$channels,out.format=s16" \
        -device virtio-sound-pci,audiodev=snd0 "$@" || return $?
    if ! bash scripts/deploy.sh "$name" > "$work/deploy.log" 2>&1; then
        echo 'Driver deployment incomplete' >&2
        return 1
    fi
}

stop_sound() {
    "${QVM[@]}" sudo "$name" 'pid=$(slay -p io-snd)
        case "$pid" in ""|*[!0-9]*) exit 1 ;; esac
        kill -'"$1"' "$pid" || exit 1
        i=0
        while kill -0 "$pid" 2>/dev/null; do
            i=$((i + 1))
            test "$i" -lt 6 || exit 1
            sleep 1
        done'
}

start_sound() {
    "${QVM[@]}" sudo "$name" "io-snd -c /tmp/$1 </dev/null >/tmp/vsnd-start.log 2>&1
        waitfor /dev/snd/controlC0 5"
}

guest_cleanup() {
    guest_down
    if [[ -n ${work:-} ]]; then
        rm -f -- "$work/"*
        rmdir -- "$work"
    fi
}
