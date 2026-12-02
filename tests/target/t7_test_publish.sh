#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."

work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
dest=$work/sound
commit=$(git rev-parse HEAD 2>/dev/null || git.exe rev-parse HEAD)
commit=${commit%$'\r'}
mkdir "$dest"
printf '%s\n' '# Loading guide' '' 'Leave this line alone.' 'Source commit: old' > "$dest/HOW-TO-LOAD.md"
bash scripts/publish-shared.sh --scratch "$dest" "$commit"
printf '%s\n' '# Loading guide' '' 'Leave this line alone.' "Source commit: $commit" > "$work/expected"
cmp "$work/expected" "$dest/HOW-TO-LOAD.md"
test "$(cat "$dest/SOURCE-COMMIT.txt")" = "$commit"
cmp build/x86_64/sndrv-ctrl-virtio_snd.so "$dest/x86_64/sndrv-ctrl-virtio_snd.so"
cmp build/x86_64/vsnd-info "$dest/x86_64/vsnd-info"
cmp build/aarch64le/sndrv-ctrl-virtio_snd.so "$dest/aarch64le/sndrv-ctrl-virtio_snd.so"
cmp build/aarch64le/vsnd-info "$dest/aarch64le/vsnd-info"
cmp conf/io_snd_virtio.conf "$dest/io_snd_virtio.conf"
(cd "$dest" && sha256sum --check SHA256SUMS)
if bash scripts/publish-shared.sh --scratch "$dest" "0000000000000000000000000000000000000000"; then
    echo 'FAIL: accepted a different source commit' >&2
    exit 1
fi
cmp "$work/expected" "$dest/HOW-TO-LOAD.md"

printf '# Loading guide\r\n\r\nLeave this line alone.\r\n' > "$dest/HOW-TO-LOAD.md"
bash scripts/publish-shared.sh --scratch "$dest" "$commit" > /dev/null
printf '# Loading guide\r\n\r\nSource commit: %s\r\n\r\nLeave this line alone.\r\n' "$commit" > "$work/expected"
cmp "$work/expected" "$dest/HOW-TO-LOAD.md"
echo 'PASS: scratch copy matches the build and keeps the loading guide'
