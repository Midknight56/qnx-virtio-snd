#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."

usage() {
    echo "usage: $0 --scratch <directory> <tested-commit> | --shared <tested-commit>" >&2
    exit 2
}

shared=/mnt/d/Projects/qnx-entries/_shared/sound
case ${1:-} in
    --scratch)
        [[ $# == 3 ]] || usage
        dest=$(realpath -m -- "$2")
        commit=$3
        shared=$(realpath -m -- "$shared")
        [[ $dest != "$shared" && $dest != "$shared/"* ]] || usage
        ;;
    --shared)
        [[ $# == 2 ]] || usage
        dest=$shared
        commit=$2
        ;;
    *) usage ;;
esac

git_cmd=(git)
if ! git rev-parse --is-inside-work-tree >/dev/null 2>&1; then
    git_cmd=(git.exe)
fi
head=$("${git_cmd[@]}" rev-parse HEAD)
if [[ $commit != "${head%$'\r'}" ]]; then
    echo 'Expected the full commit ID of the tested checkout' >&2
    exit 1
fi
changes=$("${git_cmd[@]}" status --porcelain -- src conf tools scripts/build.sh)
if [[ -n $changes ]]; then
    echo 'Commit the build inputs before staging the tested files' >&2
    exit 1
fi

driver=sndrv-ctrl-virtio_snd.so
arches=(x86_64 aarch64le)
artifacts=(io_snd_virtio.conf SOURCE-COMMIT.txt)
for arch in "${arches[@]}"; do
    for file in "$driver" vsnd-info; do
        test -s "build/$arch/$file"
        artifacts+=("$arch/$file")
    done
done
test -s conf/io_snd_virtio.conf
if [[ $1 == --shared ]]; then
    test -f "$dest/HOW-TO-LOAD.md"
fi

mkdir -p -- "$dest"
exec 9<"$dest"
flock -x 9
stage=$(mktemp -d "$dest/.stage.XXXXXXXX")
trap 'rm -rf -- "$stage"' EXIT
for arch in "${arches[@]}"; do
    if [[ -L $dest/$arch ]]; then
        echo 'Expected an architecture directory inside the destination' >&2
        exit 1
    fi
    mkdir -p -- "$stage/$arch" "$dest/$arch"
    cp -p -- "build/$arch/$driver" "build/$arch/vsnd-info" "$stage/$arch/"
done
cp -- conf/io_snd_virtio.conf "$stage/"
printf '%s\n' "$commit" > "$stage/SOURCE-COMMIT.txt"
if [[ -f $dest/HOW-TO-LOAD.md ]]; then
    python3 - "$dest/HOW-TO-LOAD.md" "$stage/HOW-TO-LOAD.md" "$commit" <<'PY'
import re
import sys
from pathlib import Path

guide, output, commit = sys.argv[1:]
text = Path(guide).read_bytes()
line = b"Source commit: " + commit.encode("ascii")
text, count = re.subn(rb"(?m)^Source commit: [^\r\n]*", line, text)
if count > 1:
    raise SystemExit("Loading guide has more than one source commit line")
if count == 0:
    newline = b"\r\n" if b"\r\n" in text else b"\n"
    first, sep, rest = text.partition(newline)
    text = first + newline * 2 + line + newline + (rest if sep else b"")
Path(output).write_bytes(text)
PY
fi

(cd "$stage" && sha256sum "${artifacts[@]}" > SHA256SUMS && sha256sum --check SHA256SUMS)
for file in "${artifacts[@]}"; do
    mv -T -- "$stage/$file" "$dest/$file"
done
if [[ -f $stage/HOW-TO-LOAD.md ]]; then
    mv -T -- "$stage/HOW-TO-LOAD.md" "$dest/HOW-TO-LOAD.md"
fi
mv -T -- "$stage/SHA256SUMS" "$dest/SHA256SUMS"
(cd "$dest" && sha256sum --check SHA256SUMS)
