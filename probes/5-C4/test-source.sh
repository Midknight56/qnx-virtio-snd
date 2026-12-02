#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"

if [[ ! -f fetch-source.sh ]]; then
    printf '%s\n' 'FAIL: fetch-source.sh is missing' >&2
    exit 1
fi

bash fetch-source.sh
source_tree=work/qemu
for tag in v8.2.2 v10.1.2; do
    git -C "$source_tree" rev-parse --verify "refs/tags/$tag^{commit}"
    git -C "$source_tree" show "$tag:hw/audio/virtio-snd.c" |
        awk '/^static void virtio_snd_pcm_out_cb/ { out = 1 } /^static void virtio_snd_pcm_in_cb/ { in_cb = 1 } END { exit !(out && in_cb) }'
    git -C "$source_tree" show "$tag:include/hw/audio/virtio-snd.h" |
        awk '/VirtIOSound/ { found = 1 } END { exit !found }'
    printf 'PASS: %s sound source and header\n' "$tag"
done

if ! git -C "$source_tree" merge-base v8.2.2 v10.1.2 >/dev/null; then
    printf '%s\n' 'FAIL: sound source tags have no visible common ancestor' >&2
    exit 1
fi
history=$(git -C "$source_tree" log --format=%s v8.2.2..v10.1.2 -- hw/audio/virtio-snd.c)
if [[ -z "$history" ]]; then
    printf '%s\n' 'FAIL: no sound source history between tags' >&2
    exit 1
fi
printf 'PASS: sound source history available\n'
