#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 || ! $1 =~ ^[a-z0-9][a-z0-9-]{0,30}$ ]]; then
    printf 'usage: %s <guest>\n' "$0" >&2
    exit 2
fi

guest=$1
cd -- "$(dirname -- "$0")"
work=$PWD/t7-work
mkdir -p -- "$work"
run=$(mktemp -d "$work/run.XXXXXXXX")
remote=

finish() {
    if [[ -n $remote ]]; then
        qvm ssh "$guest" "rm -f '$remote/jfk.wav' '$remote/ggml-base.en.bin' '$remote/transcript.txt'; rmdir '$remote'" || true
    fi
    printf 'playback through the driver: not yet\n'
    exit 1
}
trap finish EXIT

fetch() {
    local name=$1 url=$2 checksum=$3
    if [[ ! -f $work/$name ]] ||
        ! printf '%s  %s\n' "$checksum" "$work/$name" | sha256sum --check --status; then
        curl --fail --silent --show-error --location --retry 2 --max-time 180 \
            --output "$run/$name" "$url"
        printf '%s  %s\n' "$checksum" "$run/$name" | sha256sum --check
        mv -f -- "$run/$name" "$work/$name"
    fi
}

speech_url=https://raw.githubusercontent.com/ggml-org/whisper.cpp/b0a11594aec50892a02cd8d129eee2dfe93a8bb8/samples/jfk.wav
model_url=https://huggingface.co/ggerganov/whisper.cpp/resolve/0b364b566045a405be7225ee1e415a073e04da77/ggml-base.en.bin
fetch jfk.wav "$speech_url" 59dfb9a4acb36fe2a2affc14bacbee2920ff435cb13cc314a08c13f66ba7860e
fetch ggml-base.en.bin "$model_url" a03779c86df3323075f5e796cb2ce5029f00ec8869eee3fdfb897afe36c6d002

guest_path='PATH="$HOME/bin:$PATH"; export PATH'
if ! qvm ssh "$guest" "$guest_path; command -v whisper-cli"; then
    printf 'guest needs whisper-cli on PATH or in $HOME/bin\n' >&2
    exit 1
fi

remote_path=$(qvm ssh "$guest" 'mktemp -d /tmp/vsnd-t7.XXXXXXXX')
if [[ ! $remote_path =~ ^/tmp/vsnd-t7\.[A-Za-z0-9]{8}$ ]]; then
    printf 'unexpected guest work directory\n' >&2
    exit 1
fi
remote=$remote_path
qvm put "$guest" "$work/jfk.wav" "$work/ggml-base.en.bin" "$remote"

printf 'Listening run files: %s\n' "$run"
TIMEFORMAT='Whisper wall time including SSH: %3R s'
if ! { time qvm ssh "$guest" "$guest_path; whisper-cli -m '$remote/ggml-base.en.bin' -f '$remote/jfk.wav' -l en -t 4 -ng -otxt -of '$remote/transcript'" \
    >"$run/whisper.log" 2>&1; } 2>"$run/wall.txt"; then
    printf 'Whisper transcript command did not complete. See %s/whisper.log\n' "$run" >&2
    exit 1
fi
cat "$run/wall.txt"
qvm get "$guest" "$remote/transcript.txt" "$run"
python3 t7_wer.py t7_expected.txt "$run/transcript.txt"
