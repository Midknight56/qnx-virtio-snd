#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
output=/mnt/d/Projects/qnx-entries/_data/qnx-virtio-snd/film
mode=${1:-capture}
case "$mode:$#" in capture:0|capture:1|check:1|test:1|record:2|render:2) ;;
    *) echo 'Usage: bash film/make.sh [capture | check | test | record NEW_DIR | render DIR]' >&2; exit 2 ;;
esac
for tool in ffmpeg ffprobe tesseract; do
    command -v "$tool" >/dev/null
done

record() {
    mkdir -- "$1"
    bash film/record.sh "$1" gate
    bash film/record.sh "$1" live
}

case $mode in
    test) python3 -Bu -m unittest discover -s film -v ;;
    check) python3 -Bu film/check.py "$output" evidence/film ;;
    record) record "$2" ;;
    render) python3 -Bu film/capture.py "$2" "$output" evidence/film ;;
    capture)
        work=$(mktemp -d -t vsnd-film.XXXXXXXX)
        trap 'rm -rf -- "$work"' EXIT
        trap 'exit 130' INT
        trap 'exit 143' TERM
        record "$work/recordings"
        python3 -Bu film/capture.py "$work/recordings" "$output" evidence/film
        ;;
esac
