#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."

work=$(mktemp -d)
trap 'rm -r -- "$work"' EXIT
mkdir -p "$work"/{bin,scripts,tests/target,tools,build/x86_64}
cp scripts/gate.sh "$work/scripts/"
cp tests/target/guest.sh "$work/tests/target/"
printf 'driver\n' > "$work/build/x86_64/sndrv-ctrl-virtio_snd.so"
export CASE_LOG="$work/calls"
export PATH="$work/bin:$PATH"
unset VSND_STRICT_TIMING

cat > "$work/tools/qvm" <<'SH'
#!/usr/bin/env bash
if [[ $1 == list ]]; then
    printf 'NAME STATE SSH\nfixture-peer active 22200\nfixture-off inactive 22210\n'
fi
if [[ $1 == sudo ]]; then
    echo 'vsnd: jacks=0 streams=2 chmaps=0'
fi
if [[ $1 == up || $1 == down ]]; then
    printf '%s %s\n' "$1" "$2" >> "$CASE_LOG"
fi
SH
cat > "$work/bin/qvm" <<'SH'
#!/usr/bin/env bash
echo 'Unexpected guest launcher from PATH' >&2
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
if [[ ${0##*/} == t3.sh ]]; then
    echo 'Capture safety waits: 0 (limit 30)'
fi
if [[ ${0##*/} == t5.sh ]]; then
    echo 'cycles=1000 underruns=1 failed_cycles=0 active_guests=1'
    case ${VSND_STRICT_TIMING:-} in
        0) exit 0 ;;
        1) exit 1 ;;
        *) echo 'Missing timing mode'; exit 2 ;;
    esac
fi
if [[ ${0##*/} == t6.sh ]]; then
    printf '%s: kill_player\nPASS: restart_sound\nPASS: reset_device\n' "${KILL_RESULT:-FAIL}"
    [[ ${KILL_RESULT:-FAIL} == PASS ]]
fi
SH
done

if VSND_VM=fixture-peer bash "$work/scripts/gate.sh" S0 > "$work/reserved" 2>&1; then
    echo 'FAIL: a running guest was accepted'
    exit 1
fi
grep -Fxq 'Guest already in use: fixture-peer' "$work/reserved"
[[ ! -e $CASE_LOG ]]

set +e
VSND_VM=stage2-fixture bash "$work/scripts/gate.sh" > "$work/table"
status=$?
set -e
expected=$(cat <<'END'
up stage2-fixture
down stage2-fixture
t2.sh stage2-fixture
t3.sh stage2-fixture
t4.sh stage2-fixture
t5.sh stage2-fixture
t6.sh stage2-fixture
up stage2-fixture
t7.sh stage2-fixture
down stage2-fixture
END
)
if [[ $(cat "$CASE_LOG") != "$expected" ]]; then
    printf 'FAIL: wrong gate calls\n'
    cat "$CASE_LOG"
    exit 1
fi
[[ $status == 1 ]]
if ! grep -qE '^\| T5 \|.*GREEN.*\| 1 \|' "$work/table"; then
    echo 'FAIL: the gate must pass the default timing mode to T5'
    grep -F '| T5 |' "$work/table"
    exit 1
fi
grep -qE '^\| T3 \|.*GREEN.*[Ss]afety waits: 0.*\| 1 \|' "$work/table"
grep -qE '^\| T4 \|.*GREEN.*\| 1 \|' "$work/table"
grep -qE '^\| T6 \|.*RED.*player kill.*5 K.*\| 1 \|' "$work/table"
grep -qE '^\| T6 \|.*sound restart.*GREEN.*device reset.*GREEN' "$work/table"
if grep -q 'T5 long' "$work/table"; then
    echo 'FAIL: long case is part of the default gate'
    exit 1
fi
if grep -q 'guard:' "$work/table"; then
    echo 'FAIL: raw guest output in the table'
    exit 1
fi
status=0
KILL_RESULT=PASS VSND_STRICT_TIMING=1 VSND_VM=stage2-fixture bash "$work/scripts/gate.sh" \
    > "$work/strict" || status=$?
if [[ $status != 1 ]] || ! grep -qE '^\| T5 \|.*RED \(exit 1\).*\| 1 \|' "$work/strict"; then
    echo 'FAIL: the gate must pass strict timing to T5 and report its exit'
    grep -F '| T5 |' "$work/strict"
    exit 1
fi
echo 'PASS: the gate passes default and strict timing to T5'
rm -- "$work/tests/target/t7.sh"
status=0
KILL_RESULT=PASS VSND_VM=stage2-fixture bash "$work/scripts/gate.sh" > "$work/table" || status=$?
[[ $status == 1 ]]
grep -qF '| T7 | Speech check | RED (not built) | 1 |' "$work/table"

cat > "$work/bin/powershell.exe" <<'SH'
#!/usr/bin/env bash
[[ $* == '-NoProfile -File D:\Projects\qnx-hackathon\tools\is-gaming.ps1' ]] || exit 3
exit "${GAMING_STATUS:?}"
SH
chmod +x "$work/bin/powershell.exe"
cp tests/target/t5.sh "$work/tests/target/t5.sh"
for status_and_exit in 0:2 1:77 2:1; do
    status=0
    GAMING_STATUS=${status_and_exit%:*} bash "$work/tests/target/t5.sh" --long invalid/guest \
        >"$work/long" 2>&1 || status=$?
    if [[ $status != "${status_and_exit#*:}" ]]; then
        echo "FAIL: wrong exit from the long case with gaming check $status_and_exit"
        cat "$work/long"
        exit 1
    fi
done
echo 'PASS: gate runs capture, mixer and short formats, counts guests and reports recovery results'
echo 'PASS: explicit long case checks whether the PC is free before reserving a guest'
