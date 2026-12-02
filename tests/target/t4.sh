#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

name=${1:-${VSND_VM:-}}
guest_lock
work=$(mktemp -d)
trap 'rm -r -- "$work"' EXIT
trap 'exit 130' INT
trap 'exit 143' TERM
bash tools/check-mixer.sh "$name" "$work/mix"
