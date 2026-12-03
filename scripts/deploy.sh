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

# Only the warning image reserves direct playback for the service.
if [[ ${2:-} == --chime ]]; then
    "${QVM[@]}" put "$name" build/x86_64/chimed build/x86_64/chime conf/start_chimed.sh /tmp
    "${QVM[@]}" sudo "$name" 'set -eu
        sed "s/^disable_sw_mixer=.*/disable_sw_mixer=1/" /tmp/io_snd_virtio.conf > /etc/io_snd_chime.conf
        cp /tmp/chimed /tmp/chime /usr/bin/
        chmod 755 /usr/bin/chimed /usr/bin/chime
        cp /tmp/start_chimed.sh /etc/startup/start_chimed.sh
        chmod 755 /etc/startup/start_chimed.sh
        startup=/system/etc/startup/post_startup.sh
        hook="/bin/sh /etc/startup/start_chimed.sh"
        if ! grep -Fxq "$hook" "$startup"; then
            case "$(head -n 1 "$startup")" in
                "#!/bin/sh") ;;
                *) echo "Expected quick start boot hook is missing" >&2; exit 1 ;;
            esac
            awk -v hook="$hook" "{ print } NR == 1 { print hook }" "$startup" > "$startup.chime"
            chmod 555 "$startup.chime"
            mv -f "$startup.chime" "$startup"
        fi'
fi
