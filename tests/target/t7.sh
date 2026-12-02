#!/usr/bin/env bash
set -euo pipefail

if [[ $# != 1 || ! $1 =~ ^[a-z0-9][a-z0-9-]{0,30}$ ]]; then
    printf 'usage: %s <guest>\n' "$0" >&2
    exit 2
fi

guest=$1
cd -- "$(dirname -- "$0")"
source ./guest.sh
work=$PWD/t7-work
mkdir -p -- "$work"
run=$(mktemp -d "$work/run.XXXXXXXX")
remote=

finish() {
    if [[ -n $remote ]]; then
        "${QVM[@]}" ssh "$guest" "rm -f '$remote/'*.wav '$remote/'*.raw '$remote/'*.txt '$remote/ggml-base.en.bin'; rmdir '$remote'" || true
    fi
}
trap finish EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

info=$("${QVM[@]}" info "$guest")
recording=$(sed -n 's/^sound=virtio-sound-pci -> //p' <<< "$info")
if [[ ! -f $recording || ! -r $recording ]]; then
    echo 'Start the guest with bash tools/qvm up <guest> --sound to get a readable WAV recording' >&2
    exit 1
fi
if command -v ffmpeg >/dev/null; then
    ffmpeg=ffmpeg
elif command -v ffmpeg.exe >/dev/null; then
    ffmpeg=ffmpeg.exe
else
    echo 'The host needs ffmpeg to prepare the audio' >&2
    exit 1
fi
echo "Listening run files: $run"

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
poem_url=https://archive.org/download/shortpoetry_002_librivox/poison_tree_wb_jc_64kb.mp3
model_url=https://huggingface.co/ggerganov/whisper.cpp/resolve/0b364b566045a405be7225ee1e415a073e04da77/ggml-base.en.bin
fetch jfk.wav "$speech_url" 59dfb9a4acb36fe2a2affc14bacbee2920ff435cb13cc314a08c13f66ba7860e
fetch poison-tree.mp3 "$poem_url" e8f3c18696353f4b4faba91f9654a25d4f2fdc1294fad8a63306e268f12cdfe9
fetch ggml-base.en.bin "$model_url" a03779c86df3323075f5e796cb2ce5029f00ec8869eee3fdfb897afe36c6d002

guest_path='PATH="$HOME/bin:$PATH"; export PATH'
if ! "${QVM[@]}" ssh "$guest" "$guest_path; command -v whisper-cli" >"$run/package.log" 2>&1; then
    if ! "${QVM[@]}" sudo "$guest" 'apk --repositories-file /dev/null --repository https://repo.oss.qnx.com/8.0.5/extra add whisper.cpp' \
        >>"$run/package.log" 2>&1; then
        echo "Could not prepare the guest speech package. See $run/package.log" >&2
        exit 1
    fi
fi

remote_path=$("${QVM[@]}" ssh "$guest" 'mktemp -d /tmp/vsnd-t7.XXXXXXXX')
if [[ ! $remote_path =~ ^/tmp/vsnd-t7\.[A-Za-z0-9]{8}$ ]]; then
    printf 'unexpected guest work directory\n' >&2
    exit 1
fi
remote=$remote_path
"${QVM[@]}" put "$guest" "$work/ggml-base.en.bin" "$remote"

play_and_record() {
    local label=$1 fixture=$2 trim=${3:-}
    local raw=$run/$label.raw wave=$run/$label.wav start frames whisper_input
    test -r "$fixture" && test -s "$fixture"
    "$ffmpeg" -nostdin -hide_banner -loglevel error -i pipe:0 \
        -af "${trim}apad=pad_dur=0.5" -ar 48000 -ac 2 -f s32le pipe:1 <"$fixture" >"$raw"
    frames=$(( $(stat -c %s "$raw") / 8 ))
    # The pad alone is 24000 frames.
    test "$frames" -gt 24000
    # The player drains whole periods. Finish the last period with silence.
    frames=$(( (frames + 959) / 960 * 960 ))
    truncate -s "$(( frames * 8 ))" "$raw"
    "${QVM[@]}" put "$guest" "$raw" "$remote"
    start=$(python3 -B t7_record.py "$recording")
    # Speech can use a larger buffer because this check scores the words.
    timeout 75 "${QVM[@]}" ssh "$guest" "aplay --fatal-errors -D hw:0,0 -t raw -f S32_LE -r48000 -c2 \
        --period-size=960 --buffer-size=7680 '$remote/$label.raw'"
    sleep 0.3
    python3 -B t7_record.py "$recording" "$start" "$frames" "$run/$label-capture.wav"
    whisper_input=$wave
    if [[ $ffmpeg == ffmpeg.exe ]]; then
        whisper_input=$(wslpath -w "$wave")
    fi
    "$ffmpeg" -nostdin -hide_banner -loglevel error -i pipe:0 -ac 1 -ar 16000 -c:a pcm_s16le \
        "$whisper_input" <"$run/$label-capture.wav"
    "${QVM[@]}" put "$guest" "$wave" "$remote"
    if ! "${QVM[@]}" ssh "$guest" "$guest_path; whisper-cli -m '$remote/ggml-base.en.bin' -f '$remote/$label.wav' \
        -l en -t 2 -ng -np -otxt -of '$remote/$label'" >"$run/$label-whisper.log" 2>&1; then
        echo "Could not write the $label transcript. See $run/$label-whisper.log" >&2
        exit 1
    fi
    "${QVM[@]}" get "$guest" "$remote/$label.txt" "$run"
}

result=0
play_and_record jfk "$work/jfk.wav"
printf 'JFK recording: '
python3 -B t7_wer.py t7_expected.txt "$run/jfk.txt" || result=1
play_and_record poison-tree "$work/poison-tree.mp3" 'atrim=start=9.35,asetpts=PTS-STARTPTS,'
printf 'A Poison Tree recording: '
python3 -B t7_wer.py t7_expected_poison_tree.txt "$run/poison-tree.txt" || result=1
exit "$result"
