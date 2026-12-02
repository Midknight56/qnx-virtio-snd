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

configure_matrix() {
    stop_sound TERM || return 1
    if [[ $1 == direct ]]; then
        "${QVM[@]}" sudo "$name" 'sed "s/^disable_sw_mixer=.*/disable_sw_mixer=1/" \
            /tmp/io_snd_virtio.conf > /tmp/vsnd-matrix.conf' || return 1
    else
        # All eight input rates have a whole number of frames in 40 ms.
        "${QVM[@]}" sudo "$name" 'sed "s/^sw_mixer_ms=.*/sw_mixer_ms=40/" \
            /tmp/io_snd_virtio.conf > /tmp/vsnd-matrix.conf &&
            echo sw_mixer_rate=L48000 >> /tmp/vsnd-matrix.conf' || return 1
    fi
    start_sound vsnd-matrix.conf
}

# 5 C4 lists these rates in the playback offer. Require all eight in the live offer as well.
rates=(8000 11025 16000 22050 32000 44100 48000 64000)

direct_capture_rate() {
    # Arm the recorder before playback with the rate used by the direct path.
    case "$1" in
        8000|16000|32000) echo 48000 ;;
        11025|22050) echo 44100 ;;
        *) echo "$1" ;;
    esac
}

check_offer() {
    local offer offered_rates rate
    offer=$("${QVM[@]}" ssh "$name" 'aplay --dump-hw-params --fatal-errors -D hw:0,0 -t raw -f S32_LE -r48000 -c2 /dev/null' 2>&1) || return 1
    offered_rates=$(sed -n 's/^RATE: //p' <<< "$offer" | tr -cs '0-9' ' ')
    for rate in "${rates[@]}"; do
        if [[ " $offered_rates " != *" $rate "* ]]; then
            echo "FAIL: $rate Hz is missing from the playback offer" >&2
            return 1
        fi
    done
    printf 'Playback offer includes these rates in Hz: %s\n' "${rates[*]}"
}

monitor() {
    python3 - "$work/monitor" "$1" <<'PY'
import json
import socket
import sys


def request(stream, command, arguments=None):
    message = {"execute": command}
    if arguments:
        message["arguments"] = arguments
    stream.write(json.dumps(message).encode() + b"\n")
    while line := stream.readline():
        reply = json.loads(line)
        if "error" in reply:
            raise SystemExit(reply["error"]["desc"])
        if "return" in reply:
            return reply["return"]
    raise SystemExit("Monitor closed the connection")


with socket.socket(socket.AF_UNIX) as sock:
    sock.settimeout(5)
    sock.connect(sys.argv[1])
    with sock.makefile("rwb", buffering=0) as stream:
        if "QMP" not in json.loads(stream.readline()):
            raise SystemExit("Monitor greeting missing")
        request(stream, "qmp_capabilities")
        print(request(stream, "human-monitor-command", {"command-line": sys.argv[2]}), end="")
PY
}

trim_capture() {
    # Keep every frame between the first and last frame containing a signal.
    python3 - "$work/take.wav" "$work/trimmed.wav" <<'PY'
import sys
import wave

with wave.open(sys.argv[1], "rb") as take:
    params = take.getparams()
    width = params.nchannels * params.sampwidth
    samples = take.readframes(params.nframes)
if len(samples) != params.nframes * width:
    raise SystemExit("Incomplete recording")
zero = bytes(width)
start, end = 0, len(samples)
while start < end and samples[start:start + width] == zero:
    start += width
while end > start and samples[end - width:end] == zero:
    end -= width
with wave.open(sys.argv[2], "wb") as take:
    take.setparams(params)
    take.writeframes(samples[start:end])
PY
}

matrix_state() {
    # The playback node lists the hardware parent first when mixing.
    # With mixing off it lists the single active playback subchannel.
    awk -v mode="$1" '
        /^pcmC0D0p[ (]/ { playback = 1; next }
        /^[^[:space:]]/ { playback = 0 }
        playback && /SW MIX PCM/ { mixed = 1 }
        playback && /RUNNING/ { running = 1 }
        playback && running && /Rate =/ {
            if (mixed != (mode == "mixed")) exit 1
            for (i = 1; i <= NF; ++i) {
                if ($i == "Rate") rate = $(i + 2)
                if ($i == "Format") format = $(i + 2)
                if ($i == "Voices") channels = $(i + 2)
            }
            sub(/^.*->/, "", rate)
            sub(/^.*->/, "", format)
            sub(/^.*->/, "", channels)
            if (rate !~ /^[0-9]+$/ || channels !~ /^[12]$/ || format !~ /^s(16|32)l$/) exit 1
            printf "%s %s %s\n", rate, channels, toupper(substr(format, 1, length(format) - 1))
            exit
        }
    ' "$2"
}

matrix_case() {
    local mode=$1 rate=$2 channels=$3 format=$4 period=$(( $2 / 25 ))
    local capture_rate capture_channels=$channels expected_format=$format device=hw:0,0
    capture_rate=$(direct_capture_rate "$rate")
    if [[ $mode == mixed ]]; then
        capture_rate=48000 capture_channels=2 expected_format=S32 device=default
    fi
    tone matrix.wav "$rate" "$channels" "$format" 2 || return 1
    "${QVM[@]}" put "$name" "$work/matrix.wav" /tmp || return 1
    # Close each take before opening the next one on this recording backend.
    local capture_state
    monitor "wavcapture $work/take.wav snd0 $capture_rate 16 $capture_channels" || return 1
    capture_state=$(monitor 'info capture') || return 1
    if [[ $capture_state != *"$work/take.wav"* ]]; then
        echo 'FAIL: recording did not start' >&2
        return 1
    fi
    local status=0
    timeout 25 "${QVM[@]}" ssh "$name" "
        aplay -v --fatal-errors -D $device --period-size=$period --buffer-size=$((4 * period)) \
            /tmp/matrix.wav >/tmp/matrix-player.log 2>&1 &
        player=\$!
        sleep 1
        cat /dev/snd/stateC0
        wait \$player || exit \$?
        sed -n 's/^  period_size *: /Player period frames: /p' /tmp/matrix-player.log" \
        > "$work/state.log" || status=$?
    monitor 'stopcapture 0' || return 1
    local actual driver_rate driver_channels driver_format
    actual=$(matrix_state "$mode" "$work/state.log") || actual=
    if [[ -z $actual ]]; then
        echo 'FAIL: no active driver parameters in the playback state' >&2
        return 1
    fi
    read -r driver_rate driver_channels driver_format <<< "$actual"
    printf 'Requested rate: %s Hz. Received rate: %s Hz. Driver format: %s. Driver channels: %s.\n' \
        "$rate" "$driver_rate" "$driver_format" "$driver_channels"
    if [[ $driver_format != "$expected_format" || $driver_channels != "$capture_channels" ]]; then
        printf 'FAIL: expected driver format %s and %s channels\n' "$expected_format" "$capture_channels" >&2
        return 1
    fi
    if [[ $mode == mixed && $driver_rate != "$capture_rate" ]]; then
        echo 'FAIL: mixer rate differs from the fixed setting' >&2
        return 1
    fi
    if ((status)); then
        echo "FAIL: player or playback state command exited with status $status" >&2
        return 1
    fi
    local checks=()
    if ((driver_channels == 1)); then
        checks+=(--qemu-mono-sum)
    fi
    local player_period
    player_period=$(sed -n 's/^Player period frames: //p' "$work/state.log")
    if [[ ! $player_period =~ ^[1-9][0-9]*$ ]]; then
        echo 'FAIL: no negotiated player period' >&2
        return 1
    fi
    # The player rounds its final write up to a whole period. The upper bound
    # includes that padding even if the recorder emits zeros at the edge.
    local frames=$((2 * driver_rate))
    local padding=$(( (player_period - (2 * rate) % player_period) % player_period ))
    padding=$(( (padding * driver_rate + rate - 1) / rate ))
    local trim=0
    if [[ $rate != "$driver_rate" ]]; then
        # The resampler rings briefly at the beginning and end of the tone.
        # Exclude those edges from signal checks and keep them in the frame count.
        trim=2
    fi
    local edge_frames=$((driver_rate * trim / 1000))
    local min_frames=$((frames - 1 - edge_frames))
    local max_frames=$((frames + padding + edge_frames))
    checks+=(--lead-ms "$trim" --tail-ms "$trim")
    printf 'Player period: %s frames. Recording window: %s to %s frames.\n' \
        "$player_period" "$min_frames" "$max_frames"
    trim_capture || return 1
    python3 tests/target/wavcheck.py "$work/trimmed.wav" --rate "$driver_rate" --channels "$driver_channels" \
        --format S16 --frequency 440 --rms-min 0.24 --rms-max 0.28 --frames "$max_frames" \
        --max-short "$((max_frames - min_frames))" --silence-ms 1 "${checks[@]}"
}

failed=0
check_rate() {
    local mode=$1 rate=$2 format channels
    for format in S16 S32; do
        for channels in 1 2; do
            printf 'Checking %s %s at %s Hz with %s channels\n' "$mode" "$format" "$rate" "$channels"
            if ! matrix_case "$mode" "$rate" "$channels" "$format"; then
                failed=$((failed + 1))
            fi
        done
    done
}

matrix_guest() {
    rm -f -- "$work/monitor"
    audio_guest "$2" 2 -qmp "unix:$work/monitor,server=on,wait=off"
    configure_matrix "$1"
}

matrix_guest mixed 48000
for rate in "${rates[@]}"; do
    check_rate mixed "$rate"
done
guest_down

for rate in "${rates[@]}"; do
    matrix_guest direct "$(direct_capture_rate "$rate")"
    if [[ $rate == "${rates[0]}" ]]; then
        check_offer
    fi
    check_rate direct "$rate"
    guest_down
done

tone cycle.wav 48000 2 S32 0.16
audio_guest 48000 2
"${QVM[@]}" put "$name" "$work/cycle.wav" /tmp
printf 'Cycle run active guests at start: %s\n' "$(guest_count)"
cycle_status=0
QVM_TIMEOUT=900 "${QVM[@]}" ssh "$name" '
    i=0
    failed=0
    underruns=0
    while [ "$i" -lt 1000 ]; do
        i=$((i + 1))
        if ! aplay -D hw:0,0 --period-size=960 --buffer-size=3840 \
            /tmp/cycle.wav >/tmp/vsnd-cycle.log 2>&1; then
            failed=$((failed + 1))
            echo "FAIL: playback cycle $i"
        fi
        count=$(grep -ic underrun /tmp/vsnd-cycle.log)
        underruns=$((underruns + count))
    done
    echo "cycles=$i underruns=$underruns failed_cycles=$failed"
    test "$failed" -eq 0
' > "$work/cycles.log" || cycle_status=$?
cat "$work/cycles.log"
if [[ ${VSND_STRICT_TIMING:-0} == 1 ]] && grep -qE 'underruns=[1-9][0-9]*' "$work/cycles.log"; then
    echo 'FAIL: strict timing requires zero cycle underruns'
    cycle_status=1
fi
printf 'Cycle run active guests at end: %s\n' "$(guest_count)"
guest_down
if ((cycle_status == 0)); then
    echo 'PASS: 1000 open, play, stop and close cycles'
fi
if (( failed )); then
    echo "FAIL: $failed of 64 format cases"
    exit 1
fi
echo 'PASS: all 64 format cases'
exit "$cycle_status"
