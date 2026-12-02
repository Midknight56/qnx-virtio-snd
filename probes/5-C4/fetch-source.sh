#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"

source_tree=work/qemu
mkdir -p -- "$source_tree"
if [[ ! -d "$source_tree/.git" ]]; then
    git init --quiet "$source_tree"
fi

upstream=https://gitlab.com/qemu-project/qemu.git
mirror=https://github.com/qemu/qemu.git

# Both tags need a common ancestor for the file history comparison.
if ! git -C "$source_tree" merge-base v8.2.2 v10.1.2 >/dev/null 2>&1; then
    refs=(refs/tags/v8.2.2:refs/tags/v8.2.2 refs/tags/v10.1.2:refs/tags/v10.1.2)
    git -C "$source_tree" fetch --quiet --no-tags --shallow-since=2023-10-01 "$upstream" "${refs[@]}" ||
        git -C "$source_tree" fetch --quiet --no-tags --shallow-since=2023-10-01 "$mirror" "${refs[@]}"
fi
