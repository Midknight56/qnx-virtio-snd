#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

name=${1:?usage: t9-chime.sh GUEST}
guest_lock
mkdir -p build
work=$(mktemp -d "$PWD/build/chime-target.XXXXXX")
echo "Chime test files: $work"
trap guest_down EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
echo "Active guests before boot: $(guest_count)"

for file in chimed chime; do
    if [[ ! -x build/x86_64/$file ]]; then
        echo "Missing chime build: $file" >&2
        exit 1
    fi
done
: "${QNX_TARGET:?source ~/qnx800/qnxsdp-env.sh}"
qcc -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror tests/target/t9-chime-probe.c \
    -lasound -o "$work/chime-probe"

audio=(-audiodev "wav,id=snd0,path=$work/out.wav,out.frequency=48000,out.channels=2,out.format=s16"
       -device virtio-sound-pci,audiodev=snd0)
guest_up -- -no-reboot "${audio[@]}"
echo "Active guests on fresh boot: $(guest_count)"
"${QVM[@]}" ssh "$name" 'test ! -e /dev/chime'
if ! scripts/deploy.sh "$name" --chime >"$work/deploy.log" 2>&1; then
    echo "Chime deployment incomplete. See $work/deploy.log" >&2
    exit 1
fi
"${QVM[@]}" sudo "$name" 'test -x /usr/bin/chimed && test -x /etc/startup/start_chimed.sh'
# The guest may close this connection while it shuts down (ssh exit 255). The loop below
# still requires the guest to exit, so a lost connection here is not a pass by itself.
"${QVM[@]}" sudo "$name" 'on -d shutdown -q </dev/null >/dev/null 2>&1' || true
for ((attempt=0; attempt<10; ++attempt)); do
    if ! guest_active "$name"; then
        break
    fi
    sleep 1
done
if (( attempt == 10 )); then
    echo "Guest did not exit for the chime reboot check" >&2
    exit 1
fi
guest_down
guest_up --keep -- "${audio[@]}"
echo "Active guests after reboot: $(guest_count)"
if ! "${QVM[@]}" ssh "$name" 'waitfor /dev/chime 15 && waitfor /dev/name/local/chimed 5' \
        >"$work/ready.log" 2>&1; then
    "${QVM[@]}" sudo "$name" 'ls -l /usr/bin/chimed /etc/startup/start_chimed.sh /dev/snd;
        cat /var/log/chime-start.log /var/log/chime-sound.log /var/log/chimed.log' \
        >"$work/boot.log" 2>&1 || true
    echo "Chime endpoints absent after reboot. See $work/ready.log and $work/boot.log" >&2
    exit 1
fi
echo 'PASS both request paths present after reboot'

"${QVM[@]}" put "$name" "$work/chime-probe" tests/target/t9-chime-guest.sh /tmp
result=0
timeout 40 "${QVM[@]}" ssh "$name" 'sh /tmp/t9-chime-guest.sh' || result=$?
"${QVM[@]}" sudo "$name" 'cat /var/log/chimed.log' > "$work/service.log"
guest_down
echo "Active guests after cleanup: $(guest_count)"
(( result == 0 )) || exit "$result"
python3 tests/target/t9-chime-check.py "$work/out.wav" "$work/service.log"
