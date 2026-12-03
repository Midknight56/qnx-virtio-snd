#!/bin/sh
set -eu

mode=$1
count=$2
load_pid=
ready=/tmp/chime-deadline-load-ready
cleanup() {
    if [ -n "$load_pid" ]; then
        kill "$load_pid" 2>/dev/null || true
        wait "$load_pid" 2>/dev/null || true
        rm -f "$ready"
    fi
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

if [ "$mode" = loaded ]; then
    rm -f "$ready"
    /tmp/chime-deadline load "$ready" &
    load_pid=$!
    waitfor "$ready" 20
    cat "$ready"
    kill -0 "$load_pid"
fi

/tmp/chime-deadline send "$count"
if [ -n "$load_pid" ]; then
    kill -0 "$load_pid"
fi
