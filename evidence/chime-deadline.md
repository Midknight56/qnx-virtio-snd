# Warning chime deadline

The deadline is 20 ms from receipt by the chime service. A start is the
service's first observation that the device returned the first period of
that warning as played. A period is a block of 960 audio frames. Both
records use `CLOCK_MONOTONIC` inside the guest.

The service opens the playback device directly. A fresh prepare reclaims
the old buffers and resets the playback position. The service checks for
an advance of at least one period and a successful return in the driver's
used queue counters. It also checks that the prepare count is unchanged
and no return errors occurred. The recorded time includes the wait until
the service observes the return. The raw rows also include when the
service first observed the period queued.

Both sessions measure our chime service and driver in the QEMU emulator
on a shared desktop PC. Each session sends 500 warnings. It alternates
`/dev/chime` writes and native messages and uses the same random wait
sequence from 100 to 400 ms. The loaded session copies 64 MiB between
two buffers in each of two threads, one per guest processor.

`pidin` showed the first three priorities before and after the sessions.
The chime service sets its playback priority. The test identifies the
driver threads from their call stacks and sets their priorities in the
guest. The interrupt signal carries priority 42 to hold that setting
during playback. The load program records its priority when all copies
are ready.

| Thread | Priority | Scheduling |
| --- | ---: | --- |
| Chime playback | 40 | FIFO |
| Driver playback worker | 41 | FIFO |
| Driver interrupt thread | 42 | FIFO |
| Load threads | 10 | Normal |

FIFO means first in, first out for ready threads at the same priority.

## Results

All 1,000 warnings started. The test requires every warning to start and
at least 99% to start within 20 ms in each session. Both sessions missed
the deadline rule.

| Guest | Asked | Started | Within 20 ms | Median start | Worst start | Active guests before / after | Host load before / after |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | --- |
| Quiet | 500 | 500 | 1 (0.2%) | 31.055 ms | 77.605 ms | 10 / 10 | 8.76, 8.88, 11.19 / 9.61, 9.08, 10.94 |
| Loaded | 500 | 500 | 37 (7.4%) | 28.198 ms | 662.463 ms | 10 / 6 | 10.81, 9.36, 11.01 / 14.51, 11.52, 11.50 |

The host load numbers are the averages for 1, 5 and 15 minutes from
`uptime` in the host shell. There were 8 active guests before boot and
6 after cleanup.

The median wait from observed queue to observed return was 17.900 ms in
the quiet guest and 18.233 ms in the loaded guest. In the slowest loaded
request, 640.801 ms elapsed before the service observed the first period
in the queue.

[Raw request rows](chime-deadline.csv)

## Command

```bash
source ~/qnx800/qnxsdp-env.sh
bash scripts/build.sh
set -o pipefail
bash tests/target/t10-chime-deadline.sh qnx-virtio-snd-g60 2>&1 | tee build/chime-deadline-after.txt
```

## Checks

With four requests per session before adding the return record, the
checker reported the following.

```text
quiet: asked 4, started 0, within 20 ms 0, worst unavailable, median unavailable
loaded: asked 4, started 0, within 20 ms 0, worst unavailable, median unavailable
FAIL chime deadline rule
```

All eight requests were accepted. The test had no first return records
to count. Separate checker inputs passed at 99% and were rejected at 98%
and with a missing start. The request parsing and tone tests passed.
The driver transport and playback checks passed.

The sound regression check accepted both request paths and confirmed
that the new warning replaced the seatbelt tone. Its first recording
check counted 18 intervals where it expected 17. One 5 ms window
contained the end of the 550 Hz tone and the start of the 1100 Hz tone.
The pitch check counted the mixed window as a separate tone.
The same test on a fresh guest passed and found all 17 expected tones.
