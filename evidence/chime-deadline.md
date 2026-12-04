# Warning chime deadline

A warning starts when its first audio block enters the device queue.
The deadline is 20 ms from receipt by the chime service. Every warning
must enter the queue, and at least 99% must meet the deadline in each
session. The service also records when the device returns the first
block as played. Both records use the guest's `CLOCK_MONOTONIC` clock.
They include the wait until the service sees each counter advance.

The playback device stays open and prepared. It plays silence between
chimes. Each block has 240 frames, or 5 ms at 48 kHz. The service writes
up to three blocks ahead. A new request replaces the older pattern at
the next block available to write. The service counts from the first
block of the stream to match each request with its own queue and return.

Both sessions measure this project's chime service and driver on QEMU
test machines on a shared desktop PC. Each session sends 500 warnings. It
alternates writes to `/dev/chime` and native messages. Both sessions
use the same random gaps of 100 to 400 ms. The loaded session runs two
threads, one per guest processor. Each thread copies 64 MiB between
two buffers.

The service sets its playback priority. The test sets the driver
playback worker priority and reads the interrupt thread priority as
observed. The transport uses its shared interrupt priority setting.
FIFO serves ready threads at the same priority in arrival order.

| Thread | Priority | Scheduling |
| --- | ---: | --- |
| Chime playback | 40 | FIFO |
| Driver playback worker | 41 | FIFO |
| Driver interrupt thread | 10 | Round robin |
| Load threads | 10 | Normal |

## Results

Both sessions passed the 99% rule. The driver recorded one prepare for
the whole run and zero return errors. The quiet session had one late
queue record, request 278. The loaded session had none.

| Guest | Asked | Queued | Queued within 20 ms | Queue median | Queue worst | Returned | Returned within 20 ms | Return median | Return worst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Quiet | 500 | 500 | 499 (99.8%) | 5.689 ms | 61.777 ms | 500 | 472 | 11.401 ms | 61.782 ms |
| Loaded | 500 | 500 | 500 (100%) | 5.215 ms | 12.615 ms | 500 | 500 | 5.221 ms | 12.621 ms |

The service can see the queue and return advance in the same check.
The recorded times show when the service saw each event.

| Guest | Active guests before / after | Host load before / after |
| --- | ---: | --- |
| Quiet | 9 / 10 | 7.94, 10.16, 10.66 / 9.03, 9.55, 10.35 |
| Loaded | 9 / 7 | 9.56, 9.65, 10.37 / 14.15, 11.33, 10.86 |

Host load came from `uptime` over 1, 5 and 15 minutes. The host had
8 active guests before boot and 7 after cleanup.

[Raw request rows](chime-deadline.csv)

## Second run, 3 Dec 2026

Same test, same 500 warnings per session, run inside the shared timing lock on commit 99e05da. It started at
11:30 AM with 4 active guests on the PC and 41 GB free, and ended at 11:37 AM with 7 active. Both sessions passed
the 99% rule.

| Guest | Asked | Queued | Queued within 20 ms | Queue median | Queue worst | Returned | Returned within 20 ms | Return median | Return worst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Quiet | 500 | 500 | 499 (99.8%) | 5.968 ms | 22.692 ms | 500 | 479 | 13.934 ms | 30.768 ms |
| Loaded | 500 | 500 | 498 (99.6%) | 5.274 ms | 32.439 ms | 500 | 498 | 5.285 ms | 34.276 ms |

Late queue records: quiet request 80 (message, gap 175 ms, 22.692 ms); loaded request 54 (message, gap 132 ms,
32.439 ms) and request 55 (device, gap 305 ms, 27.043 ms).

[Raw request rows, second run](chime-deadline-run2.csv)

## Total across both runs

Both runs count. Neither replaces the other.

| Guest | Runs | Asked | Queued | Queued within 20 ms | Queue worst |
| --- | ---: | ---: | ---: | ---: | ---: |
| Quiet | 2 | 1000 | 1000 | 998 (99.8%) | 61.777 ms |
| Loaded | 2 | 1000 | 1000 | 998 (99.8%) | 32.439 ms |

## Checks

Running the revised checker against the previous 1,000 request capture
gave the following result before changing the service.

```text
quiet: asked 500, queued 500, within 20 ms 412, worst 50.183 ms, median 13.218 ms
loaded: asked 500, queued 500, within 20 ms 425, worst 640.801 ms, median 8.224 ms
FAIL chime deadline rule
```

The checker passed with exactly 99% queued within 20 ms and returns
after 20 ms. It rejected 98% and a missing queue record. The host
checks passed for request parsing, tone shape, transport and playback.

The recorded tone check passed after reboot. Both request paths
worked. It checked the pitch and length of 17 tones and confirmed that
the warning cut the seatbelt tone before it ended. Both test guests
were stopped at the end.

## Commands

```bash
source ~/qnx800/qnxsdp-env.sh
bash scripts/build.sh
set -o pipefail
bash tests/target/t10-chime-deadline.sh qnx-virtio-snd-g60 500 2>&1 | tee build/5-t2-after.txt
bash tests/target/t9-chime.sh qnx-virtio-snd-g61 2>&1 | tee build/5-t2-t9.txt
```
