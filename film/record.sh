#!/usr/bin/env bash
# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
set -eo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.."
root=$PWD
recordings=$(realpath -m -- "${1:?Provide a recording directory}")
mode=${2:-live}
case $mode in
    live) name=qnx-virtio-snd-g12 ;;
    gate) name=qnx-virtio-snd-g13 ;;
    chime)
        name=${3:-qnx-virtio-snd-g70}
        [[ $name =~ ^qnx-virtio-snd-g7[0-9]$ ]] || exit 2
        ;;
    *) exit 2 ;;
esac
mkdir -p -- "$recordings"
source ~/qnx800/qnxsdp-env.sh
set -u
export QVM_BASEPORT=30900

work=$(mktemp -d -t vsnd-film-source.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
mkdir "$work/source"
cd "$work/source"
tar -C "$root" --exclude=__pycache__ -cf - conf scripts src tests tools | tar -xf -
chmod +x scripts/deploy.sh
source tests/target/guest.sh

exec 7>"${TMPDIR:-/tmp}/vsnd-film-$name.lock"
flock -n 7 || { echo "A film run already owns $name" >&2; exit 1; }
if guest_active "$name"; then
    echo "Guest already in use: $name" >&2
    exit 1
fi

cleanup() {
    "${QVM[@]}" down "$name" >/dev/null
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
bash scripts/build.sh >"$recordings/build-$mode.log" 2>&1

if [[ $mode == gate ]]; then
    result=0
    VSND_VM=$name bash scripts/gate.sh >"$recordings/gate.txt" 2>&1 || result=$?
    mkdir -p "$recordings/gate-logs"
    cp build/gate-*/*.log "$recordings/gate-logs/"
    if (( result == 0 )); then
        echo 'All eight gate rows are GREEN.'
    else
        echo "See the gate records in $recordings" >&2
        exit 1
    fi
    exit 0
fi

export FILM_REPO=$root
bash "$root/film/guest-audio.sh" "$name" "$recordings" "$mode"
