#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.." || exit 1
source tests/target/guest.sh

skeleton() (
    set -eu
    guest_lock || exit $?
    test -s build/x86_64/sndrv-ctrl-virtio_snd.so || { echo "driver missing"; exit 1; }
    trap guest_down EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    guest_up --sound || exit $?
    scripts/deploy.sh "$name" || { echo "driver deployment incomplete"; exit 1; }
    for ((i=0; i<10; ++i)); do
        if counts=$(qvm sudo "$name" slog2info | grep -Eo 'vsnd: jacks=[0-9]+ streams=[0-9]+ chmaps=[0-9]+' | tail -1) && [[ -n $counts ]]; then
            echo "$counts"
            [[ $counts == 'vsnd: jacks=0 streams=2 chmaps=0' ]]
            return $?
        fi
        sleep 1
    done
    echo "driver count record missing"
    return 1
)

before() (
    set -eu
    name=${1:?expected the name of a fresh guest}
    work=$(mktemp -d)
    trap 'rm -f "$work/vsnd-440.wav"; rmdir "$work"' EXIT
    python3 - "$work/vsnd-440.wav" <<'PY'
import array
import math
import sys
import wave

rate = 48000
samples = array.array("h", (int(8192 * math.sin(2 * math.pi * 440 * n / rate))
                            for n in range(rate * 6)))
if sys.byteorder != "little":
    samples.byteswap()
with wave.open(sys.argv[1], "wb") as wav:
    wav.setparams((1, 2, rate, 0, "NONE", ""))
    wav.writeframes(samples.tobytes())
PY
    qvm put "$name" "$work/vsnd-440.wav" /tmp
    echo '440 Hz, 48000 frames per second, mono, 6 seconds of input'
    echo 'aplay /tmp/vsnd-440.wav'
    if output=$(qvm ssh "$name" 'aplay /tmp/vsnd-440.wav' 2>&1); then
        echo 'unexpected playback before deployment'
        exit 1
    else
        rc=$?
    fi
    printf '%s\n' "$output"
    echo "player exit $rc"
    [[ $rc == 1 ]] && grep -Fiq 'audio open error: No such device' <<< "$output"
)

speech() (
    set -eu
    guest_lock || exit $?
    trap guest_down EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    guest_up --sound || exit $?
    scripts/deploy.sh "$name" || exit $?
    bash tests/target/t7.sh "$name"
)

if [[ ${1:-} == before && $# == 2 ]]; then
    before "$2"
    exit $?
fi
name=${VSND_VM:-vsnd-gate}
if [[ ${1:-} == S0 && $# == 1 ]]; then
    skeleton
    exit $?
fi
if [[ $# != 0 ]]; then echo "usage: $0 [S0 | before qvm-name]" >&2; exit 2; fi
red=0
gate_red() { printf '| %s | %s | RED (%s) |\n' "$1" "$2" "$3"; ((red+=1)); }
gate_case() {
    local test=$1 checks=$2
    shift 2
    local color status
    if "$@" >/dev/null 2>&1; then
        color=GREEN
    else
        status=$?
        if [[ $test == 'T5 long' && $status == 77 ]]; then
            gate_red "$test" "$checks" 'skipped while gaming'
        else
            gate_red "$test" "$checks" "exit $status"
        fi
        return
    fi
    printf '| %s | %s | %s |\n' "$test" "$checks" "$color"
}
echo '| Test | Checks | Result |'
echo '| --- | --- | --- |'
if result=$(skeleton); then
    printf '| S0 | Fresh boot and counts | GREEN (%s) |\n' "$(tail -1 <<< "$result")"
else
    printf '| S0 | Fresh boot and counts | RED (%s) |\n' "$(tail -1 <<< "$result")"
    ((red+=1))
fi
if make -s -C tests/host check-proto check-stream >/dev/null 2>&1; then
    echo '| T1 | Core and fake device | GREEN (proto and stream host suites) |'
else
    echo '| T1 | Core and fake device | RED (make -C tests/host check-proto check-stream) |'
    ((red+=1))
fi
gate_case T2 '440 Hz playback' bash tests/target/t2.sh "$name"
gate_red T3 'Capture' 'card integration pending in 5 J'
gate_red T4 'Two playback clients' 'mixer pending in 5 F'
gate_case T5 'Format matrix and repeated use' bash tests/target/t5.sh "$name"
gate_case T6 'Recovery' bash tests/target/t6.sh "$name"
if [[ -f tests/target/t7.sh ]]; then
    gate_case T7 'Speech check' speech
else
    gate_red T7 'Speech check' 'not built'
fi
gate_case 'T5 long' 'One hour of playback' bash tests/target/t5.sh --long "$name"
(( red == 0 ))
