#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
QVM=(bash "$PWD/tools/qvm")
name=${1:?usage: deploy.sh qvm-name}
dll=sndrv-ctrl-virtio_snd.so
"${QVM[@]}" put "$name" "build/x86_64/$dll" conf/io_snd_virtio.conf /tmp

# Ask the service manager to stop any sound instance that it supervises.
services=$("${QVM[@]}" sudo "$name" 'slmctl -n /dev/slm-init "active -v"')
while read -r component; do
    [[ $component =~ ^[[:alnum:]_.-]+$ ]] || exit 1
    "${QVM[@]}" sudo "$name" "slmctl -n /dev/slm-init \"stop $component\""
done < <(awk '$2 ~ /(^|\/)io-snd$/ {print $1}' <<< "$services")

# A previous deployment has its own sound manager.
"${QVM[@]}" sudo "$name" 'running() { pidin -p io-snd ar | grep -Eq "^ *[0-9]+ "; }
if running; then
    slay -f io-snd
    for attempt in 1 2 3 4 5; do running || exit 0; sleep 1; done
    exit 1
fi'
"${QVM[@]}" sudo "$name" "cp /tmp/$dll /usr/lib/$dll.new && chmod 755 /usr/lib/$dll.new && mv -f /usr/lib/$dll.new /usr/lib/$dll"
"${QVM[@]}" sudo "$name" 'io-snd -c /tmp/io_snd_virtio.conf </dev/null >/tmp/vsnd-start.log 2>&1'
"${QVM[@]}" sudo "$name" 'waitfor /dev/snd/controlC0 5 && pidin -p io-snd ar | grep -q "io-snd -c /tmp/io_snd_virtio.conf"'
