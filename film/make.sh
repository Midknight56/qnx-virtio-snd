#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -eo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
output=/mnt/d/Projects/qnx-entries/_data/qnx-virtio-snd/film
mode=${1:-capture}
case "$mode:$#" in capture:0|capture:1|check:1|test:1|record:2|render:2) ;;
    *) echo 'Usage: bash film/make.sh [capture | check | test | record NEW_DIR | render DIR]' >&2; exit 2 ;;
esac

work=$(mktemp -d -t vsnd-film.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
export PYTHONDONTWRITEBYTECODE=1

tools=${VSND_FILM_TOOLS:-}
if [[ -z $tools ]]; then
    packages=(ffmpeg tesseract-ocr tesseract-ocr-eng python3-pil fonts-dejavu-core)
    mkdir -p "$work/download" "$work/packages"
    (
        cd "$work/download"
        apt-get -s --no-install-recommends install "${packages[@]}" |
            sed -n 's/^Inst \([^ ]*\).*/\1/p' > packages.txt
        if [[ -s packages.txt ]]; then xargs -r apt-get download < packages.txt >&2; fi
        for package in ./*.deb; do
            if [[ -f $package ]]; then dpkg-deb -x "$package" "$work/packages"; fi
        done
    )
    tools=$work/packages/usr
fi
libs=$tools/lib/x86_64-linux-gnu
export PATH="$tools/bin:$PATH"
export LD_LIBRARY_PATH="$libs:$libs/blas:$libs/lapack${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export PYTHONPATH="$tools/lib/python3/dist-packages${PYTHONPATH:+:$PYTHONPATH}"
if [[ -d $tools/share/tesseract-ocr/5/tessdata ]]; then
    export TESSDATA_PREFIX="$tools/share/tesseract-ocr/5/tessdata"
fi
if [[ -d $tools/share/fonts/truetype/dejavu ]]; then
    export VSND_FILM_FONTS="$tools/share/fonts/truetype/dejavu"
fi

case $mode in
    test) python3 -Bu film/test_check.py -v ;;
    check) python3 -Bu film/check.py "$output" "$root/evidence/film" ;;
    record) bash film/record.sh "$2" ;;
    render) python3 -Bu film/capture.py "$2" "$output" "$root/evidence/film" ;;
    capture)
        bash film/record.sh "$work/recordings"
        python3 -Bu film/capture.py "$work/recordings" "$output" "$root/evidence/film"
        ;;
esac
