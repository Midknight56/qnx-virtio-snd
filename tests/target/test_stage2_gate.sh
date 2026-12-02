#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."

work=$(mktemp -d)
trap 'rm -r -- "$work"' EXIT
mkdir -p "$work"/{bin,scripts,tests/target,build/x86_64}
cp scripts/gate.sh "$work/scripts/"
cp tests/target/guest.sh "$work/tests/target/"
printf 'driver\n' > "$work/build/x86_64/sndrv-ctrl-virtio_snd.so"
export CASE_LOG="$work/calls"
export PATH="$work/bin:$PATH"

cat > "$work/bin/qvm" <<'SH'
#!/usr/bin/env bash
if [[ $1 == sudo ]]; then
    echo 'vsnd: jacks=0 streams=2 chmaps=0'
fi
if [[ $1 == up || $1 == down ]]; then
    printf '%s %s\n' "$1" "$2" >> "$CASE_LOG"
fi
SH
cat > "$work/bin/systemctl" <<'SH'
#!/usr/bin/env bash
exit 1
SH
cat > "$work/bin/make" <<'SH'
#!/usr/bin/env bash
exit 0
SH
cp "$work/bin/make" "$work/scripts/deploy.sh"
chmod +x "$work/bin/"* "$work/scripts/deploy.sh"

for id in 2 3 4 5 6 7; do
    cat > "$work/tests/target/t$id.sh" <<'SH'
#!/usr/bin/env bash
printf '%s %s\n' "${0##*/}" "$*" >> "$CASE_LOG"
echo 'guard: no raw guest output in the table'
[[ ${0##*/} != t6.sh ]]
SH
done

set +e
VSND_VM=stage2-fixture bash "$work/scripts/gate.sh" > "$work/table"
status=$?
set -e
expected=$(cat <<'END'
up stage2-fixture
down stage2-fixture
t2.sh stage2-fixture
t5.sh stage2-fixture
t6.sh stage2-fixture
up stage2-fixture
t7.sh stage2-fixture
down stage2-fixture
t5.sh --long stage2-fixture
END
)
if [[ $(cat "$CASE_LOG") != "$expected" ]]; then
    printf 'FAIL: wrong gate calls\n'
    cat "$CASE_LOG"
    exit 1
fi
[[ $status == 1 ]]
grep -qE '^\| T3 \|.*RED.*5 J' "$work/table"
grep -qE '^\| T4 \|.*RED.*5 F' "$work/table"
grep -qE '^\| T6 \|.*RED \(exit 1\)' "$work/table"
grep -qE '^\| T5 long \|.*GREEN' "$work/table"
if grep -q 'guard:' "$work/table"; then
    echo 'FAIL: raw guest output in the table'
    exit 1
fi
rm -- "$work/tests/target/t7.sh"
status=0
VSND_VM=stage2-fixture bash "$work/scripts/gate.sh" > "$work/table" || status=$?
[[ $status == 1 ]]
grep -qF '| T7 | Speech check | RED (not built) |' "$work/table"
echo 'PASS: gate names each guest, records pending work and runs the long case last'
