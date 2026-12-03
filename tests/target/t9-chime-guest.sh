#!/bin/sh
set -eu

/tmp/chime-probe deny
if printf '%s\n' invalid > /dev/chime 2>/dev/null; then
    echo 'Invalid request was accepted' >&2
    exit 1
fi

for route in device message; do
    for tone in ding warn seatbelt; do
        if [ "$route" = device ]; then
            printf '%s\n' "$tone" > /dev/chime
        else
            /usr/bin/chime "$tone"
        fi
        sleep 2
    done
    echo "PASS all three requests through $route"
done

printf '%s\n' seatbelt > /dev/chime
/tmp/chime-probe pause
/usr/bin/chime warn
sleep 2
