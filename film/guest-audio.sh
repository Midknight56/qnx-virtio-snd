#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail
source tests/target/guest.sh
name=$1
recordings=$2
mode=${3:-live}
work=$(mktemp -d -t vsnd-film-audio.XXXXXXXX)
pids=()
cleanup() {
    guest_down
    for pid in "${pids[@]}"; do
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    done
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
guest_lock

server=unix:$work/audio
daemon=(pulseaudio)
daemon_env=()
if ! command -v pulseaudio >/dev/null; then
    pulse=${VSND_PULSE_ROOT:-$HOME/vsnd-pulse}
    modules=("$pulse"/usr/lib/pulse-*/modules)
    libs=("$pulse"/usr/lib/*-linux-gnu/pulseaudio)
    daemon=("$pulse/usr/bin/pulseaudio" "--dl-search-path=${modules[0]}")
    daemon_env=("LD_LIBRARY_PATH=${modules[0]}:${libs[0]}:${libs[0]%/pulseaudio}")
fi
cat >"$work/audio.conf" <<EOF
.fail
load-module module-native-protocol-unix socket=$work/audio auth-anonymous=1 auth-cookie-enabled=0
load-module module-null-sink sink_name=source format=s16le rate=48000 channels=2
load-module module-null-sink sink_name=recording format=s16le rate=48000 channels=2
EOF
env "${daemon_env[@]}" PULSE_RUNTIME_PATH="$work/run" PULSE_STATE_PATH="$work/state" \
    "${daemon[@]}" -n -F "$work/audio.conf" --daemonize=no --use-pid-file=no \
    --exit-idle-time=-1 --disable-shm=yes >"$recordings/audio-server.log" 2>&1 &
pids+=("$!")
for ((i=0; i<50; ++i)); do
    pactl --server="$server" info >/dev/null 2>&1 && break
    sleep 0.1
done
pactl --server="$server" info >/dev/null

audio=(-audiodev "pa,id=snd0,server=$server,in.name=source.monitor,out.name=recording,in.frequency=48000,in.channels=2,in.format=s16,in.latency=20000,out.frequency=48000,out.channels=2,out.format=s16,out.latency=20000"
       -device virtio-sound-pci,audiodev=snd0)

record_take() {
    parec --server="$server" --device=recording.monitor --raw --format=s16le --rate=48000 \
        --channels=2 --latency-msec=20 >"$work/device.raw" 2>"$recordings/audio-capture.log" &
    pids+=("$!")
    for ((i=0; i<50; ++i)); do
        [[ -s $work/device.raw ]] && break
        sleep 0.1
    done
    test -s "$work/device.raw"
    local port result=0
    port=$("${QVM[@]}" info "$name" | sed -n 's/^ssh_port=\([0-9]*\) .*/\1/p')
    echo 'Recording the guest terminal and device sound.'
    python3 -B "$FILM_REPO/film/session.py" "$name" "$port" "$work" "$recordings" "$mode" || result=$?
    kill "${pids[-1]}"
    wait "${pids[-1]}" || true
    unset 'pids[-1]'
    ffmpeg -v error -y -f s16le -ar 48000 -ac 2 -i "$work/device.raw" -c:a pcm_s16le "$recordings/device.wav"
    return "$result"
}

if [[ $mode == chime ]]; then
    qcc -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror tests/target/t9-chime-probe.c \
        -lasound -o "$work/probe"
    echo 'Installing the chime service on a fresh guest.'
    guest_up -- -no-reboot -audiodev none,id=snd0 -device virtio-sound-pci,audiodev=snd0
    bash scripts/deploy.sh "$name" --chime >"$recordings/deploy.log" 2>&1
    echo 'Rebooting with the chime service installed.'
    "${QVM[@]}" sudo "$name" 'on -d sh -c "sleep 1; shutdown -q" </dev/null >/dev/null 2>&1'
    for ((i=0; i<15; ++i)); do
        guest_active "$name" || break
        sleep 1
    done
    if guest_active "$name"; then
        echo 'The recording guest is still active before the next boot.' >&2
        exit 1
    fi
    guest_down
    guest_up --keep -- "${audio[@]}"
    "${QVM[@]}" ssh "$name" 'waitfor /dev/chime 15 && waitfor /dev/name/local/chimed 5'
    "${QVM[@]}" put "$name" "$work/probe" /tmp
    record_take
    exit
fi

guest_up -- "${audio[@]}" -qmp "unix:$work/monitor,server=on,wait=off"

echo 'Preparing the fresh guest and speech fixture.'
dll=sndrv-ctrl-virtio_snd.so
"${QVM[@]}" put "$name" "build/x86_64/$dll" conf/io_snd_virtio.conf build/x86_64/vsnd-info /tmp
services=$("${QVM[@]}" sudo "$name" 'slmctl -n /dev/slm-init "active -v"')
while read -r component; do
    [[ $component =~ ^[[:alnum:]_.-]+$ ]]
    "${QVM[@]}" sudo "$name" "slmctl -n /dev/slm-init \"stop $component\""
done < <(awk '$2 ~ /(^|\/)io-snd$/ {print $1}' <<< "$services")
"${QVM[@]}" sudo "$name" "hostname vsnd-demo && cp /tmp/$dll /usr/lib/$dll && chmod 755 /usr/lib/$dll"

for entry in 440:6 660:8; do
    hz=${entry%:*}
    python3 tests/target/tone.py "$work/tone-$hz.wav" --rate 48000 --channels 2 \
        --format S32 --seconds "${entry#*:}" --frequency "$hz"
done
python3 tests/target/tone.py "$work/mix-440.wav" --rate 48000 --channels 2 \
    --format S32 --seconds 8 --frequency 440
python3 tests/target/tone.py "$work/stimulus.wav" --rate 48000 --channels 2 \
    --format S16 --seconds 40 --frequency 440
ffmpeg -v error -i "$work/stimulus.wav" -af volume=0.68266667 "$work/input.wav"

# Use the pinned fixtures and hashes from the speech test.
speech_test=tests/target/t7.sh
fetch_fixture() {
    local file=$1 url_name=$2 url checksum
    url=$(sed -n "s/^$url_name=//p" "$speech_test")
    checksum=$(awk -v file="$file" '$1 == "fetch" && $2 == file {print $4}' "$speech_test")
    [[ $url == https://* && $checksum =~ ^[0-9a-f]{64}$ ]]
    curl -fsSL --retry 2 --max-time 180 -o "$work/$file" "$url"
    printf '%s  %s\n' "$checksum" "$work/$file" | sha256sum --check --status
}
fetch_fixture jfk.wav speech_url
fetch_fixture ggml-base.en.bin model_url
if ! "${QVM[@]}" ssh "$name" 'PATH="$HOME/bin:$PATH"; command -v whisper-cli' >"$recordings/speech-setup.log" 2>&1; then
    "${QVM[@]}" sudo "$name" 'apk --repositories-file /dev/null --repository https://repo.oss.qnx.com/8.0.5/extra add whisper.cpp' \
        >>"$recordings/speech-setup.log" 2>&1
fi
ffmpeg -v error -i "$work/jfk.wav" -af apad=pad_dur=0.5 -ar 48000 -ac 2 -c:a pcm_s32le "$work/speech.wav"
"${QVM[@]}" put "$name" "$work/tone-440.wav" "$work/tone-660.wav" "$work/mix-440.wav" \
    "$work/speech.wav" "$work/ggml-base.en.bin" /tmp

pacat --server="$server" --device=source --playback --file-format=wav --latency-msec=60 "$work/input.wav" &
pids+=("$!")
record_take
