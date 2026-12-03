#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
output=/mnt/d/Projects/qnx-entries/_data/qnx-virtio-snd/film/warning-first
mode=${1:-capture}
case "$mode:$#" in capture:0|capture:1|check:1|test:1|record:2|render:2|render:3|chime:2|chime:3) ;;
    *) echo 'Usage: bash film/make.sh [capture | check | test | record NEW_DIR | render DIR [CHIME_DIR] | chime NEW_DIR [GUEST]]' >&2; exit 2 ;;
esac
for tool in ffmpeg ffprobe tesseract; do
    command -v "$tool" >/dev/null
done

main_commit() {
    local git_command=git head main
    if ! git rev-parse --git-dir >/dev/null 2>&1; then git_command=git.exe; fi
    head=$("$git_command" rev-parse --short HEAD | tr -d '\r')
    main=$("$git_command" rev-parse --short main | tr -d '\r')
    if [[ -z $head || $head != "$main" ]]; then
        echo 'Check out the current main commit before recording.' >&2
        return 1
    fi
    printf '%s\n' "$head"
}

wait_for_recording_slot() {
    local guests wsl_mb pc_kb
    while :; do
        guests=$(bash tools/qvm list | awk '$2 == "active" {n++} END {print n+0}')
        wsl_mb=$(awk '/^MemAvailable:/ {print int($2 / 1024)}' /proc/meminfo)
        pc_kb=$(powershell.exe -NoProfile -Command "(Get-CimInstance Win32_OperatingSystem).FreePhysicalMemory" | tr -dc '0-9')
        if (( guests <= 10 && wsl_mb >= 16384 && pc_kb >= 16777216 )); then return; fi
        echo 'Waiting for a recording slot and 16 GB of free memory.' >&2
        sleep 60
    done
}

take() {
    local folder=$1 scene=$2 receipt=$3 commit
    shift 3
    wait_for_recording_slot
    commit=$(main_commit)
    QVM_MINFREE_MB=16384 dbus-run-session -- bash film/record.sh "$folder" "$scene" "$@"
    if [[ $commit != "$(main_commit)" ]]; then
        echo 'The main commit changed while recording.' >&2
        return 1
    fi
    printf '%s\n' "$commit" >"$folder/$receipt"
}

record() {
    mkdir -- "$1"
    take "$1" gate gate-commit.txt >/dev/null
    take "$1" live recorded-commit.txt
    take "$1/chime" chime recorded-commit.txt
}

case $mode in
    test)
        python3 -Bu -m unittest discover -s film -v
        PYTHONPATH=film python3 -Bu -m unittest discover -s evidence/film -p test_release.py -v
        ;;
    check) python3 -Bu film/check.py "$output" evidence/film ;;
    record) record "$2" ;;
    render)
        args=()
        if [[ $# == 3 ]]; then args=(--chime "$3"); fi
        python3 -Bu film/capture.py "$2" "$output" evidence/film "${args[@]}"
        ;;
    chime)
        mkdir -- "$2"
        take "$2" chime recorded-commit.txt "${3:-qnx-virtio-snd-g70}"
        ;;
    capture)
        work=$(mktemp -d -t vsnd-film.XXXXXXXX)
        trap 'rm -rf -- "$work"' EXIT
        trap 'exit 130' INT
        trap 'exit 143' TERM
        record "$work/recordings"
        python3 -Bu film/capture.py "$work/recordings" "$output" evidence/film
        ;;
esac
