#!/bin/sh
set -eu
umask 022
export PATH=/proc/boot:/usr/bin:/usr/sbin
exec >>/var/log/chime-start.log 2>&1

io-snd -c /etc/io_snd_chime.conf </dev/null >/var/log/chime-sound.log 2>&1
waitfor /dev/snd 8
waitfor /dev/snd/pcmC0D0p 8

for node in /dev/snd/pcmC0D*p; do
    chmod 0660 "$node"
    chown 0:51700 "$node"
done

on -d /usr/bin/chimed </dev/null >/var/log/chimed.log 2>&1
