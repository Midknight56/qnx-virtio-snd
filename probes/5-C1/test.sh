#!/usr/bin/env bash
set -euo pipefail

ROOT=$(cd -- "$(dirname -- "$0")/../.." && pwd)
QVM=(bash "$ROOT/tools/qvm")

guest=${1:?usage: bash test.sh guest [guest-executable]}
probe=${2:-/tmp/check-5-c1}

if output=$("${QVM[@]}" sudo "$guest" "$probe" 2>&1); then
    printf '%s\n' "$output"
else
    status=$?
    printf '%s\n' "$output"
    printf 'FAIL: probe exited %s\n' "$status" >&2
    exit "$status"
fi

expect_line() {
    if ! grep -Exq -- "$1" <<<"$output"; then
        printf 'FAIL: missing %s\n' "$2" >&2
        exit 1
    fi
}

expect_line 'transport=modern' 'modern transport'
expect_line 'offered=0x[0-9a-f]{8}( 0x[0-9a-f]{8}){3}' 'offered feature words'
expect_line 'accepted=0x[0-9a-f]{8}( 0x[0-9a-f]{8}){3}' 'accepted feature words'
expect_line 'jacks=[0-9]+ streams=[0-9]+ chmaps=[0-9]+' 'three device counts'
printf 'PASS: modern transport, features and counts\n'
