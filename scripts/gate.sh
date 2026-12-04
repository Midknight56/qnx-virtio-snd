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
        if counts=$("${QVM[@]}" sudo "$name" slog2info | grep -Eo 'vsnd: jacks=[0-9]+ streams=[0-9]+ chmaps=[0-9]+' | tail -1) && [[ -n $counts ]]; then
            echo "$counts"
            [[ $counts == 'vsnd: jacks=0 streams=2 chmaps=0' ]] || return 1
            # Virtio 1.2 5.14.5.1: the driver posts empty event buffers at start up.
            events=$("${QVM[@]}" sudo "$name" slog2info | grep -Eo 'vsnd: event buffers=[0-9]+' | tail -1)
            echo "${events:-event buffer record missing}"
            [[ $events =~ ^vsnd:\ event\ buffers=[1-9][0-9]*$ ]]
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
    "${QVM[@]}" put "$name" "$work/vsnd-440.wav" /tmp
    echo '440 Hz, 48000 frames per second, mono, 6 seconds of input'
    echo 'aplay /tmp/vsnd-440.wav'
    if output=$("${QVM[@]}" ssh "$name" 'aplay /tmp/vsnd-440.wav' 2>&1); then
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
mkdir -p build || exit 1
log_dir=build/gate-$(date +%Y%m%d-%H%M%S-%N)
mkdir "$log_dir" || exit 1
red=0

recovery_result() {
    local output=$1 action=$2
    if grep -Fxq "PASS: $action" <<< "$output"; then
        printf GREEN
    elif grep -Fxq "FAIL: $action" <<< "$output"; then
        printf RED
    else
        printf 'not reached'
    fi
}

gate_row() {
    printf '| %s | %s | %s | %s |\n' "$1" "$2" "$3" "$4"
}

gate_case() {
    local test=$1 checks=$2
    shift 2
    local result status output detail guests kill
    local log=$log_dir/$test.log
    guests=$(guest_count 2>/dev/null || echo unknown)
    if "$@" >"$log" 2>&1; then
        result=GREEN
    else
        status=$?
        result="RED (exit $status)"
        ((red+=1))
    fi
    output=$(<"$log")
    case "$test" in
        S0)
            detail=$(grep -Ex 'vsnd: jacks=[0-9]+ streams=[0-9]+ chmaps=[0-9]+' <<< "$output")
            if [[ -n $detail ]]; then result="$result ($detail)"; fi
            ;;
        T3)
            detail=$(grep -Ex 'Capture safety waits: [0-9]+ \(limit 30\)' <<< "$output")
            if [[ -n $detail ]]; then result="$result. $detail"; fi
            ;;
        T5)
            detail=$(grep -Ex 'PASS: all 32 format cases|FAIL: [0-9]+ of 32 format cases|PASS: 1000 open, play, stop and close cycles|FAIL: playback cycle [0-9]+' <<< "$output" | paste -sd '/' -)
            if [[ -n $detail ]]; then result="$result. $detail"; fi
            ;;
        T6)
            kill=$(recovery_result "$output" kill_player)
            if [[ $kill == RED ]]; then kill='RED until 5 K merges'; fi
            result="$result. player kill $kill, sound restart $(recovery_result "$output" restart_sound), device reset $(recovery_result "$output" reset_device)"
            ;;
    esac
    gate_row "$test" "$checks" "$result" "$guests"
}
echo '| Test | Checks | Result | Active guests at start |'
echo '| --- | --- | --- | ---: |'
gate_case S0 'Fresh boot and counts' skeleton
gate_case T1 'Core and fake device' make -s -C tests/host check-proto check-stream
gate_case T2 '440 Hz playback' bash tests/target/t2.sh "$name"
gate_case T3 'Six seconds of 440 Hz capture' bash tests/target/t3.sh "$name"
gate_case T4 'Two playback clients, volume and mute' bash tests/target/t4.sh "$name"
VSND_STRICT_TIMING=${VSND_STRICT_TIMING:-0} \
    gate_case T5 'Format matrix and repeated use' bash tests/target/t5.sh "$name"
gate_case T6 'Recovery' bash tests/target/t6.sh "$name"
if [[ -f tests/target/t7.sh ]]; then
    gate_case T7 'Speech check' speech
else
    printf '%s\n' 'tests/target/t7.sh is missing' >"$log_dir/T7.log"
    gate_row T7 'Speech check' 'RED (not built)' "$(guest_count 2>/dev/null || echo unknown)"
    ((red+=1))
fi
gate_case T8 'Warning chimes through a resource manager' bash tests/target/t9-chime.sh "${VSND_CHIME_VM:-qnx-virtio-snd-g50}"
gate_case T10 'Warning chimes within 20 ms' bash tests/target/t10-chime-deadline.sh "${VSND_CHIME_DEADLINE_VM:-qnx-virtio-snd-g60}" "${CHIME_COUNT:-100}"
gate_case T11 'Prepare after drain and drop, mixer off' bash -c 'bash tests/target/t11-prepare-loop.sh "$1" "$2" "$(mktemp -u -d)"' _ "${VSND_PREPARE_VM:-qnx-virtio-snd-g80}" "${PREPARE_ROUNDS:-2000}"
(( red == 0 ))
