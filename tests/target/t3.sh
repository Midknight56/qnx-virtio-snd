#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

name=${1:-${VSND_VM:-}}
guest_lock
work=$(mktemp -d)
pulse_pid=
feed_pid=
cleanup() {
    guest_down
    for pid in "$feed_pid" "$pulse_pid"; do
        if [[ -n $pid ]]; then
            kill "$pid" 2>/dev/null || true
            wait "$pid" 2>/dev/null || true
        fi
    done
    rm -r -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

pulse=(pulseaudio)
pulse_env=()
# A kept extraction of the Ubuntu packages (see evidence/gate-stage3.md) is used when none is named.
if [[ -z ${VSND_PULSE_ROOT:-} ]] && ! command -v pulseaudio >/dev/null && [[ -x $HOME/vsnd-pulse/usr/bin/pulseaudio ]]; then
    VSND_PULSE_ROOT=$HOME/vsnd-pulse
fi
if [[ -n ${VSND_PULSE_ROOT:-} ]]; then
    modules=("$VSND_PULSE_ROOT"/usr/lib/pulse-*/modules)
    libraries=("$VSND_PULSE_ROOT"/usr/lib/*-linux-gnu/pulseaudio)
    pulse=("$VSND_PULSE_ROOT/usr/bin/pulseaudio" "--dl-search-path=${modules[0]}")
    pulse_env=("LD_LIBRARY_PATH=${modules[0]}:${libraries[0]}:${libraries[0]%/pulseaudio}${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}")
elif ! command -v pulseaudio >/dev/null; then
    echo 'Install PulseAudio or point VSND_PULSE_ROOT at an extracted PulseAudio package' >&2
    exit 1
fi

server="unix:$work/native"
cat > "$work/input.pa" <<EOF
.fail
load-module module-native-protocol-unix socket=$work/native auth-anonymous=1 auth-cookie-enabled=0
load-module module-null-sink sink_name=vsnd_stimulus format=s16le rate=48000 channels=2
load-module module-null-sink sink_name=vsnd_discard format=s16le rate=48000 channels=2
EOF
env "${pulse_env[@]}" PULSE_RUNTIME_PATH="$work/run" PULSE_STATE_PATH="$work/state" \
    "${pulse[@]}" -n -F "$work/input.pa" --daemonize=no --use-pid-file=no \
    --exit-idle-time=-1 --disable-shm=yes >"$work/pulse.log" 2>&1 &
pulse_pid=$!
for ((i=0; i<50; ++i)); do
    pactl --server="$server" info >/dev/null 2>&1 && break
    if ! kill -0 "$pulse_pid" 2>/dev/null; then
        cat "$work/pulse.log" >&2
        exit 1
    fi
    sleep 0.1
done
if ! pactl --server="$server" info >/dev/null; then
    cat "$work/pulse.log" >&2
    exit 1
fi

guest_up -- \
    -audiodev "pa,id=snd0,server=$server,in.name=vsnd_stimulus.monitor,out.name=vsnd_discard,in.frequency=48000,in.channels=2,in.format=s16,in.latency=20000,out.latency=20000" \
    -device virtio-sound-pci,audiodev=snd0
if ! bash scripts/deploy.sh "$name" >"$work/deploy.log" 2>&1; then
    echo 'Driver deployment incomplete' >&2
    exit 1
fi

python3 - "$work/tone.raw" <<'PY'
import math
import struct
import sys

period = b"".join(struct.pack("<hh", sample, sample) for sample in (
    round(8192 * math.sin(math.tau * 440 * frame / 48000))
    for frame in range(48000)
))
with open(sys.argv[1], "wb") as tone:
    for _ in range(60):
        tone.write(period)
PY
pacat --server="$server" --device=vsnd_stimulus --playback --raw \
    --format=s16le --rate=48000 --channels=2 --latency-msec=60 "$work/tone.raw" &
feed_pid=$!
for ((i=0; i<50; ++i)); do
    inputs=$(pactl --server="$server" list short sink-inputs)
    [[ -z $inputs ]] || break
    sleep 0.1
done
[[ -n $inputs ]] || { echo 'Capture stimulus did not start' >&2; exit 1; }

record='arecord -q -D hw:0,1 -f S16_LE -c 2 -r 48000 --period-size 1920 --buffer-size 7680'
timeout 20 "${QVM[@]}" ssh "$name" "$record -d 1 /tmp/vsnd-t3-warmup.wav"
timeout 25 "${QVM[@]}" ssh "$name" "$record -d 6 /tmp/vsnd-t3.wav"
"${QVM[@]}" get "$name" /tmp/vsnd-t3.wav "$work"
log=$("${QVM[@]}" sudo "$name" slog2info)
# The scored take must emit its own count after the warmup count.
mapfile -t counts < <(sed -nE 's/.*vsnd: capture safety waits=([0-9]+).*/\1/p' <<< "$log")
if (( ${#counts[@]} < 2 )); then
    echo 'Capture safety wait count missing for the scored take' >&2
    exit 1
fi
count=${counts[-1]}
printf 'Capture safety waits: %s (limit 30)\n' "$count"
checked=0
python3 tests/target/wavcheck.py "$work/vsnd-t3.wav" --rate 48000 --channels 2 \
    --format S16 --frequency 440 --rms-min 0.17 --rms-max 0.18 --frames 288000 \
    --max-short 0 --silence-ms 1 || checked=1
(( count <= 30 && checked == 0 ))
