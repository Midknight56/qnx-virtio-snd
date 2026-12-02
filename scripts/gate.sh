#!/usr/bin/env bash
set -u
cd "$(dirname "$0")/.." || exit 1

skeleton() (
    set -eu
    name=${VSND_VM:-vsnd-gate}
    [[ $name =~ ^[a-z0-9][a-z0-9-]{0,30}$ ]] || { echo "invalid machine name"; exit 2; }
    exec 9>"${TMPDIR:-/tmp}/vsnd-gate-$name.lock"
    flock -n 9 || { echo "machine reserved: $name"; exit 1; }
    if systemctl is-active --quiet "qvm-$name"; then
        echo "machine already in use: $name"
        exit 1
    fi
    test -s build/x86_64/sndrv-ctrl-virtio_snd.so || { echo "driver missing"; exit 1; }
    trap 'qvm down "$name" >/dev/null' EXIT
    qvm up "$name" --sound >/dev/null || { echo "guest unavailable"; exit 1; }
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

if [[ ${1:-} == before && $# == 2 ]]; then
    before "$2"
    exit $?
fi
if [[ ${1:-} == S0 && $# == 1 ]]; then
    skeleton
    exit $?
fi
if [[ $# != 0 ]]; then echo "usage: $0 [S0 | before qvm-name]" >&2; exit 2; fi
red=0
gate_todo() { printf '| %s | %s | RED (not built) |\n' "$1" "$2"; ((red+=1)); }
gate_target() {
    local test=$1 checks=$2 script="tests/target/${1,,}.sh"
    local result color
    if [[ ! -f $script ]]; then
        gate_todo "$test" "$checks"
        return
    fi
    if result=$(bash "$script" 2>&1); then
        color=GREEN
    else
        color=RED
        ((red+=1))
    fi
    result=$(tail -1 <<< "$result")
    result=${result//|/ }
    printf '| %s | %s | %s (%s) |\n' "$test" "$checks" "$color" "${result:-no output}"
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
gate_target T2 '440 Hz playback'
gate_target T3 'Capture'
gate_target T4 'Two playback clients'
gate_target T5 'Format matrix and repeated use'
gate_target T6 'Recovery'
gate_target T7 'Speech check'
(( red == 0 ))
