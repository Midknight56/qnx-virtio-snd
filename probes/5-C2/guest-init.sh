#!/bin/busybox sh
set -eu
trap 'rc=$?; echo "GUEST init exit: $rc"; /bin/busybox poweroff -f' EXIT

/bin/busybox mount -t devtmpfs devtmpfs /dev
/bin/busybox mount -t proc proc /proc
. /load-modules.sh

echo "GUEST Linux $(/bin/busybox uname -r)"
/bin/busybox cat /proc/asound/cards
ALSA_CONFIG_PATH=/alsa.conf /usr/bin/aplay \
    --fatal-errors -D tone --period-size=480 --buffer-size=4800 /tone.wav
echo "GUEST playback drained"
