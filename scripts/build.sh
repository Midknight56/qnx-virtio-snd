#!/usr/bin/env bash
set -eu
cd "$(dirname "$0")/.."
: "${QNX_TARGET:?source ~/qnx800/qnxsdp-env.sh}"
shopt -s nullglob
for arch in x86_64 aarch64le; do
    out="build/$arch"
    mkdir -p "$out"
    cc=(qcc "-Vgcc_nto$arch" -std=gnu11 -Wall -Wextra -Werror -Isrc/core -Isrc/qnx)
    "${cc[@]}" -fPIC -shared src/core/*.c src/qnx/*.c -lhypS -lpci \
        -o "$out/sndrv-ctrl-virtio_snd.so"
    "${cc[@]}" tools/vsnd-info.c -o "$out/vsnd-info"
    echo "built $out/sndrv-ctrl-virtio_snd.so and $out/vsnd-info"
    "${cc[@]}" src/chime/chimed.c src/chime/chime.c -lasound -lm -o "$out/chimed"
    "${cc[@]}" src/chime/client.c src/chime/chime.c -lm -o "$out/chime"
    echo "built $out/chimed and $out/chime"
done
