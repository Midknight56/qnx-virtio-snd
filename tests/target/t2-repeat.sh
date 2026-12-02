#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

name=${1:-}
count=${2:-}
if [[ $# != 2 || ! $count =~ ^[1-9][0-9]*$ ]]; then
    echo "Usage: $0 <guest> <count>" >&2
    exit 2
fi
guest_lock
work=$(mktemp -d)
trap guest_cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

python3 tests/target/tone.py "$work/vsnd-440-s32.wav" --rate 48000 --channels 2 \
    --format S32 --seconds 6 --frequency 440
audio_guest 48000 2 -qmp "unix:$work/monitor,server=on,wait=off"
"${QVM[@]}" put "$name" "$work/vsnd-440-s32.wav" /tmp

monitor() {
    python3 - "$work/monitor" "$1" <<'PY'
import json
import socket
import sys

def command(stream, name, **arguments):
    stream.write(json.dumps({"execute": name, "arguments": arguments}).encode() + b"\n")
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
        command(stream, "qmp_capabilities")
        result = command(stream, "human-monitor-command", **{"command-line": sys.argv[2]})
        print(result, end="")
PY
}

trim_tap_edges() {
    # The monitor can include silence while it is armed or stopped.
    # Keep every frame between the first and last nonzero stereo frames.
    python3 - "$1" "$2" <<'PY'
import sys
import wave

with wave.open(sys.argv[1], "rb") as tap:
    params = tap.getparams()
    width = params.nchannels * params.sampwidth
    samples = tap.readframes(params.nframes)
if len(samples) != params.nframes * width:
    raise SystemExit("Incomplete recording")
silence = bytes(width)
start, end = 0, len(samples)
while start < end and samples[start:start + width] == silence:
    start += width
while end > start and samples[end - width:end] == silence:
    end -= width
with wave.open(sys.argv[2], "wb") as take:
    take.setparams(params)
    take.writeframes(samples[start:end])
PY
}

hangs=0
bad=0
underruns=0
for ((i=1; i<=count; ++i)); do
    take="$work/take.wav"
    monitor "wavcapture $take snd0 48000 16 2"
    captures=$(monitor 'info capture')
    [[ $captures == *"$take"* ]] || { echo 'Could not start the recording'; exit 1; }
    active=$(guest_count)
    status=0
    timeout 25 "${QVM[@]}" ssh "$name" \
        'aplay -D hw:0,0 --period-size=960 --buffer-size=3840 /tmp/vsnd-440-s32.wav' \
        >"$work/player.log" 2>&1 || status=$?
    hang=no
    if [[ $status == 124 ]]; then
        hang=yes
        hangs=$((hangs + 1))
    fi
    run_underruns=$(grep -ic underrun "$work/player.log") || [[ $? == 1 ]]
    underruns=$((underruns + run_underruns))
    printf 'run=%d active_guests=%d underruns=%d player_exit=%d hang=%s\n' \
        "$i" "$active" "$run_underruns" "$status" "$hang"
    monitor 'stopcapture 0'
    if ((status)); then
        grep -iv underrun "$work/player.log" || :
        timeout 8 "${QVM[@]}" sudo "$name" slog2info |
            sed -n 's/.*\(vsnd: playback.*\)/\1/p' | tail -80 || true
    fi
    checked=0
    trim_tap_edges "$take" "$work/trimmed.wav"
    python3 tests/target/wavcheck.py "$work/trimmed.wav" --rate 48000 --channels 2 \
        --format S16 --frequency 440 --rms-min 0.255 --rms-max 0.263 --frames 288000 \
        --max-short 960 --silence-ms 1 || checked=$?
    if ((status || checked)) || [[ ${VSND_STRICT_TIMING:-0} == 1 && $run_underruns != 0 ]]; then
        bad=$((bad + 1))
    fi
    if ((i < count)); then
        stop_sound KILL
        start_sound io_snd_virtio.conf
    fi
done
printf 'runs=%d underruns=%d hangs=%d failed_runs=%d\n' "$count" "$underruns" "$hangs" "$bad"
((bad == 0))
