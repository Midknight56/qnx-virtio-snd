#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

name=${1:?usage: t10-chime-deadline.sh GUEST [COUNT]}
count=${2:-500}
if [[ ! $name =~ ^qnx-virtio-snd-g6[0-9]$ || ! $count =~ ^[1-9][0-9]{0,5}$ ]] ||
    (( $# > 2 || count % 2 != 0 )); then
    echo 'Expected a guest from g60 to g69 and a positive even count' >&2
    exit 2
fi
guest_lock
mkdir -p build
work=$(mktemp -d "$PWD/build/chime-deadline.XXXXXX")
echo "Chime deadline test files: $work"
trap guest_down EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

for file in chimed chime vsnd-info sndrv-ctrl-virtio_snd.so; do
    if [[ ! -s build/x86_64/$file ]]; then
        echo "Missing chime build: $file" >&2
        exit 1
    fi
done
: "${QNX_TARGET:?source ~/qnx800/qnxsdp-env.sh}"
qcc -Vgcc_ntox86_64 -std=gnu11 -O2 -Wall -Wextra -Werror \
    tests/target/t10-chime-deadline-guest.c -o "$work/chime-deadline"

snapshot() {
    printf '%s active guests: %s\n' "$1" "$(guest_count)"
    printf '%s host uptime: %s\n' "$1" "$(uptime)"
}

snapshot 'Before boot'
guest_up -- -audiodev "wav,id=snd0,path=$work/out.wav,out.frequency=48000,out.channels=2,out.format=s16" \
    -device virtio-sound-pci,audiodev=snd0
if ! bash scripts/deploy.sh "$name" --chime > "$work/deploy.log" 2>&1; then
    echo "Chime deployment incomplete. See $work/deploy.log" >&2
    exit 1
fi
"${QVM[@]}" put "$name" "$work/chime-deadline" tests/target/t10-chime-deadline-guest.sh \
    build/x86_64/vsnd-info /tmp
stop_sound TERM
"${QVM[@]}" sudo "$name" 'sh /etc/startup/start_chimed.sh'
"${QVM[@]}" ssh "$name" 'waitfor /dev/chime 15 && waitfor /dev/name/local/chimed 5'

play_priority=41f
"${QVM[@]}" sudo "$name" 'pidin -p io-snd mem' > "$work/driver-map.log"
# pidin cuts each call chain at a fixed width, so a thread deep in a call can hide its entry
# function. Take up to 10 samples and use the first one where each driver thread matches once.
thread_ids=
for sample in 1 2 3 4 5 6 7 8 9 10; do
    "${QVM[@]}" sudo "$name" 'pidin -p io-snd backtrace' > "$work/driver-stacks.log"
    if thread_ids=$(python3 tests/target/t10-chime-deadline-check.py threads         build/x86_64/sndrv-ctrl-virtio_snd.so "$work" 2>"$work/threads.err"); then
        echo "Driver threads found in sample $sample"
        break
    fi
    thread_ids=
    sleep 0.5
done
[[ -n $thread_ids ]] || { cat "$work/threads.err" >&2; exit 1; }
read -r driver_pid play_tid irq_tid <<< "$thread_ids"
# The driver interrupt keeps the priority delivered by the transport.
"${QVM[@]}" sudo "$name" "slay -P $play_priority -T $play_tid -m pid $driver_pid; true"

driver_priority() {
    awk -v id="$1" -v priority="$2" '
        $1 == id && $3 != "" && (priority == "" || $3 == priority) { print; found = 1 }
        END { exit !found }
    ' "$work/$3-driver.log"
}

check_priorities() {
    local play irq chime
    "${QVM[@]}" sudo "$name" "pidin -p $driver_pid -F \"%b %h %p %J\"" > "$work/$1-driver.log"
    "${QVM[@]}" sudo "$name" 'pidin -p chimed -F "%b %h %p %J"' > "$work/$1-chime.log"
    if ! play=$(driver_priority "$play_tid" "$play_priority" "$1") ||
        ! irq=$(driver_priority "$irq_tid" '' "$1") ||
        ! chime=$(awk '$2 == "chime-play" && $3 == "40f" { print; found = 1 }
            END { exit !found }' "$work/$1-chime.log"); then
        echo "Expected chime and driver priorities missing. See $work/$1 logs." >&2
        return 1
    fi
    printf '%s chime playback: %s\n%s driver playback: %s\n%s driver interrupt: %s\n' \
        "$1" "$chime" "$1" "$play" "$1" "$irq"
}

check_stream() {
    local counters
    "${QVM[@]}" sudo "$name" '/tmp/vsnd-info' > "$work/$1-stream.log" || return
    counters=$(grep -E ' counters .*prepares=[1-9][0-9]* .*device_rate=48000 .*period_frames=240 ' \
        "$work/$1-stream.log") || {
        echo "Expected a prepared 240 frame playback stream. See $work/$1-stream.log." >&2
        return 1
    }
    printf '%s playback: %s\n' "$1" "${counters#* counters }"
}

result=0
for session in quiet loaded; do
    check_priorities "$session-before"
    check_stream "$session-before" || result=1
    snapshot "$session before"
    QVM_TIMEOUT=$((count + 60)) "${QVM[@]}" ssh "$name" \
        "sh /tmp/t10-chime-deadline-guest.sh $session $count" > "$work/$session.log" || result=1
    snapshot "$session after"
    check_priorities "$session-after" || result=1
    check_stream "$session-after" || result=1
    if [[ $session == loaded ]]; then
        grep -E '^load threads=[1-9][0-9]* bytes_per_buffer=67108864 priority=10$' \
            "$work/$session.log" || result=1
    fi
done
"${QVM[@]}" sudo "$name" 'cat /var/log/chimed.log' > "$work/service.log"
python3 tests/target/t10-chime-deadline-check.py "$count" "$work" || result=$?
guest_down
snapshot 'After cleanup'
exit "$result"
