#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

if (( $# != 3 )) || [[ ! $1 =~ ^qnx-virtio-snd-g8[0-9]$ ]] ||
    [[ ! $2 =~ ^[1-9][0-9]{0,5}$ ]] || (( $2 > 100000 )); then
    echo 'usage: t11-prepare-loop.sh guest rounds new-output-directory' >&2
    exit 2
fi
name=$1
rounds=$2
logs=$(realpath -m -- "$3")
guest_lock
mkdir -- "$logs"
work=$(mktemp -d)
cleanup() {
    guest_down
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

source ~/qnx800/qnxsdp-env.sh >/dev/null
for dir in src tools scripts; do
    ln -s "$ROOT/$dir" "$work/$dir"
done
mkdir "$work/conf"
sed -e 's/\r$//' -e 's/^disable_sw_mixer=0$/disable_sw_mixer=1/' conf/io_snd_virtio.conf \
    >"$work/conf/io_snd_virtio.conf"
grep -Fxq 'disable_sw_mixer=1' "$work/conf/io_snd_virtio.conf"
bash "$work/scripts/build.sh" >"$logs/build.log" 2>&1
qcc -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror tests/target/t11-prepare-loop.c \
    -lasound -o "$work/t11-prepare-loop" >>"$logs/build.log" 2>&1

guest_up -- -audiodev "wav,id=snd0,path=$logs/out.wav,out.frequency=22050,out.channels=1,out.format=s16" \
    -device virtio-sound-pci,audiodev=snd0
bash "$work/scripts/deploy.sh" "$name" >"$logs/deploy.log" 2>&1
"${QVM[@]}" put "$name" "$work/t11-prepare-loop" "$work/build/x86_64/vsnd-info" /tmp
"${QVM[@]}" ssh "$name" 'chmod +x /tmp/t11-prepare-loop /tmp/vsnd-info'
printf 'active_start=%s\n' "$(guest_count)" | tee "$logs/guests.log"
result=0
timeout "$((rounds / 4 + 60))" "${QVM[@]}" ssh "$name" "/tmp/t11-prepare-loop $rounds" \
    >"$logs/prepare.log" 2>&1 || result=$?
printf 'active_end=%s\n' "$(guest_count)" | tee -a "$logs/guests.log"
capture=0
"${QVM[@]}" ssh "$name" /tmp/vsnd-info >"$logs/counters.log" 2>&1 || capture=$?
"${QVM[@]}" sudo "$name" 'sloginfo 2>/dev/null; slog2info' |
    sed -n 's/^.*\(vsnd: .*\)$/\1/p' >"$logs/driver.log" || capture=$?
guest_down
tail -n 4 "$logs/prepare.log"
(( result == 0 )) || exit "$result"
(( capture == 0 )) || exit "$capture"
grep -Fq 'vsnd: jacks=' "$logs/driver.log"
grep -Fxq "drain_prepares=$rounds drop_prepares=$rounds prepare_errors=0 replacement=played" \
    "$logs/prepare.log"
