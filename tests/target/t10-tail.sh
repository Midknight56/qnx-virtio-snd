#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
source tests/target/guest.sh

decode() {
    python3 - "$@" <<'PY'
import array
import collections
import itertools
import sys
import wave

period, bursts, blocks_per_burst = 126, 100, 3
mode = sys.argv[2]
resume = mode == "resume"
total = int(sys.argv[3]) if len(sys.argv) == 4 else (bursts + resume) * blocks_per_burst
guard = 310
with wave.open(sys.argv[1], "rb") as wav:
    channels = wav.getnchannels()
    rate = wav.getframerate()
    if wav.getsampwidth() != 2 or channels not in (1, 2) or rate not in (22050, 44100):
        raise SystemExit("unexpected tail recording format")
    samples = array.array("h", wav.readframes(wav.getnframes()))
if sys.byteorder != "little":
    samples.byteswap()
ratio = rate // 22050
expected_frames = period * ratio


def marker(sample):
    block = (sample - 2048 + 48) // 96
    if (1 <= block <= total or block == guard) and abs(sample - (2048 + 96 * block)) <= 2:
        return block
    return 0


counts = collections.Counter()
out_of_order = set()
highest = short = guard_frames = 0
for block, run in itertools.groupby(map(marker, samples[::channels])):
    frames = sum(1 for _ in run)
    if block == guard:
        guard_frames = max(guard_frames, frames)
        continue
    # Ignore brief plateaus from resampling a transition between markers.
    if not block or frames < 4 * ratio:
        continue
    copies = max(1, (frames + expected_frames // 2) // expected_frames)
    if block not in counts and block < highest:
        out_of_order.add(block)
    highest = max(highest, block)
    counts[block] += copies
    # Resampling rings at each edge of a whole period.
    if frames < copies * expected_frames - 14 * ratio:
        short += 1

if guard_frames < expected_frames:
    raise SystemExit("recording ended before the guard marker")
missing = sorted(set(range(1, total + 1)) - counts.keys())
repeated = sum(count - 1 for count in counts.values())
print(f"recording_rate={rate} recording_channels={channels} expected={total} "
      f"seen={len(counts)} missing={len(missing)} "
      f"missing_last={sum(block % blocks_per_burst == 0 for block in missing)} "
      f"repeated={repeated} out_of_order={len(out_of_order)} short_runs={short} "
      f"guard_frames={guard_frames}")
if missing:
    print("missing_ids=" + ",".join(map(str, missing)))
if resume:
    for label, start in [("before_pause", blocks_per_burst), ("after_pause", blocks_per_burst + 1)]:
        boundary = range(start, min(total + 1, start + bursts * blocks_per_burst), blocks_per_burst)
        print(f"{label} expected={len(boundary)} missing={sum(not counts[block] for block in boundary)} "
              f"repeated={sum(max(counts[block] - 1, 0) for block in boundary)} "
              f"out_of_order={len(out_of_order.intersection(boundary))}")
PY
}

if [[ ${1:-} == --decode ]]; then
    decode "${2:?expected recording path}" "${3:-plain}"
    exit
fi
if (( $# > 1 )) || [[ ${1:-all} != @(all|plain|drain|pad|resume|paced|resume-starved|paced-starved) ]]; then
    echo 'usage: t10-tail.sh [plain|drain|pad|resume|paced|resume-starved|paced-starved]' >&2
    exit 2
fi

source ~/qnx800/qnxsdp-env.sh >/dev/null
work=$(mktemp -d "${TMPDIR:-/tmp}/vsnd-tail.XXXXXXXX")
cleanup() {
    guest_down
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 130' INT
trap 'exit 143' TERM

# Run the shared build and deployment scripts with all products outside the checkout.
for dir in src tools scripts; do
    ln -s "$ROOT/$dir" "$work/$dir"
done
mkdir "$work/conf"
# The direct path lets the probe request S16 on the raw playback device.
sed -e 's/\r$//' -e 's/^disable_sw_mixer=0$/disable_sw_mixer=1/' conf/io_snd_virtio.conf \
    >"$work/conf/io_snd_virtio.conf"
grep -Fxq 'disable_sw_mixer=1' "$work/conf/io_snd_virtio.conf"
bash "$work/scripts/build.sh"
qcc -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror tests/target/t10-tail.c \
    -lasound -o "$work/t10-tail"

start_load_guest() {
    local name=$1 guest_started=0
    if guest_active "$name"; then
        echo "Guest already in use: $name" >&2
        return 1
    fi
    guest_up
    load_guests+=("$name")
    "${QVM[@]}" ssh "$name" 'touch /tmp/vsnd-load-ready && while :; do :; done' \
        >"$work/$name-load.log" 2>&1 &
    load_jobs+=("$!")
    "${QVM[@]}" ssh "$name" 'waitfor /tmp/vsnd-load-ready 10'
    kill -0 "${load_jobs[-1]}"
}

case_cleanup() {
    local load
    for load in "${load_guests[@]}"; do
        "${QVM[@]}" down "$load" >/dev/null
    done
    for load in "${load_jobs[@]}"; do
        wait "$load" 2>/dev/null || :
    done
    guest_down
}

counter_delta() {
    python3 - "$@" <<'PY'
import sys


def fields(line):
    return dict(field.split('=', 1) for field in line.split() if '=' in field)


app = fields(sys.argv[1])
before, after = (fields(snapshot) for snapshot in sys.argv[2:])
totals = ('submitted', 'returned_ok', 'returned_error', 'dma_interrupts',
          'prepares', 'bytes_submitted')
if not all(key in before and key in after for key in totals):
    raise SystemExit('playback counter snapshot missing')
deltas = {key: int(after[key]) - int(before[key]) for key in totals}
if any(value < 0 for value in deltas.values()):
    raise SystemExit('playback counters reset during case')
geometry = ('device_rate', 'period_bytes', 'period_frames', 'buffer_frames')
print(f"app_blocks={app.get('blocks', 'unknown')} app_padding={app.get('silent_periods', 'unknown')} "
      f"returned={deltas['returned_ok'] + deltas['returned_error']} "
      + ' '.join(f'{key}={value}' for key, value in deltas.items()) + ' '
      + ' '.join(f'{key}={after[key]}' for key in geometry))
PY
}

run_case() (
    local mode=$1 probe=${1%-starved}
    name=$2
    local load_guests=() load_jobs=()
    trap case_cleanup EXIT
    trap 'exit 130' INT
    trap 'exit 143' TERM
    guest_lock
    echo "Starting $mode on $name"
    recording=$work/$mode.wav
    guest_up -- \
        -audiodev "wav,id=snd0,timer-period=1000,path=$recording,out.frequency=22050" \
        -device virtio-sound-pci,audiodev=snd0
    bash "$work/scripts/deploy.sh" "$name" >"$work/deploy-$mode.log" 2>&1 || {
        echo "Driver deployment did not complete for $mode" >&2
        tail -n 5 "$work/deploy-$mode.log" >&2
        exit 1
    }
    "${QVM[@]}" put "$name" "$work/t10-tail" "$work/build/x86_64/vsnd-info" /tmp
    "${QVM[@]}" ssh "$name" 'chmod +x /tmp/t10-tail /tmp/vsnd-info'
    if [[ $mode == *-starved ]]; then
        exec 6>"${TMPDIR:-/tmp}/vsnd-gate-qnx-virtio-snd-g4.lock"
        exec 7>"${TMPDIR:-/tmp}/vsnd-gate-qnx-virtio-snd-g5.lock"
        flock -n 6 && flock -n 7 || { echo 'Load guests reserved' >&2; exit 1; }
        start_load_guest qnx-virtio-snd-g4
        start_load_guest qnx-virtio-snd-g5
    fi
    local before after output status=0
    before=$("${QVM[@]}" ssh "$name" /tmp/vsnd-info)
    active_start=$(guest_count)
    output=$(timeout 60 "${QVM[@]}" ssh "$name" "/tmp/t10-tail $probe") || status=$?
    active_end=$(guest_count)
    after=$("${QVM[@]}" ssh "$name" /tmp/vsnd-info)
    for job in "${load_jobs[@]}"; do
        kill -0 "$job" || { echo 'CPU load ended during the case' >&2; exit 1; }
    done
    printf 'mode=%s active_start=%s active_end=%s cpu_load_guests=%s\n' \
        "$mode" "$active_start" "$active_end" "${#load_guests[@]}"
    printf '%s\n' "$output"
    printf 'before %s\nafter %s\n' "$(grep ' counters ' <<< "$before")" "$(grep ' counters ' <<< "$after")"
    counter_delta "$output" "$before" "$after"
    timeout 60 "${QVM[@]}" ssh "$name" '/tmp/t10-tail guard'
    guest_down
    if [[ $output =~ (^|[[:space:]])blocks=([0-9]+) ]]; then
        decode "$recording" "$probe" "${BASH_REMATCH[2]}"
    else
        echo 'Playback probe did not report its block count' >&2
        exit 1
    fi
    return "$status"
)

choice=${1:-all}
result=0
for mode in plain drain pad resume paced resume-starved paced-starved; do
    [[ $choice == all || $choice == "$mode" ]] || continue
    case $mode in
        drain|paced) name=qnx-virtio-snd-g3 ;;
        *) name=qnx-virtio-snd-g2 ;;
    esac
    # Keep each case isolated so that one setup error cannot hide the other results.
    set +e
    (set -e; run_case "$mode" "$name")
    status=$?
    set -e
    if (( status != 0 )); then
        printf 'mode=%s exit=%s\n' "$mode" "$status" >&2
        result=1
    fi
done
exit "$result"
