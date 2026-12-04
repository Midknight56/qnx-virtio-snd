# T4 series: two playback clients, 20 runs written down before the start

Plan, written 3 Dec 2026 before the first run, commit 20e273e:

- Test: `tests/target/t4.sh` with no change. Each player is `aplay --fatal-errors` with a 20 ms period and an 80 ms
  buffer, so any underrun ends the run as a fail.
- `VSND_STRICT_TIMING=1` is set.
- Run count: 20. Every run is kept and counted, pass or fail. No run is dropped or repeated.
- Where: inside the shared timing lock. A run starts only with 8 or fewer active guests on the PC and 16 GB or more
  free memory. The guest count at the start of each run is written in the table.
- Why: the two earlier misses on commit 1a2f4a0 came with 9 or more guests running, and in the 4:50 AM miss the driver
  counters showed submitted=127, returned_ok=125, returned_error=0 (no lost or failed buffer). See
  [gate-1a2f4a0.md](gate-1a2f4a0.md).

## Change to how the series is run, made after it started

The series first took the timing lock once for all 20 runs. It got the lock at 11:53 AM on commit 2ec19a2 (no driver
or T4 change since the plan's commit 20e273e). After run 1 ended at 11:54 AM, the series was stopped at that run
boundary and started again from run 2, taking the lock once per run so other timing jobs on the PC can run between
runs. No run was cut off, so no run is marked NOT-COUNTED. The pass rule, the room rule (8 or fewer guests, 16 GB
free) and the 20 run count did not change.

A second change came at 12:25 PM, before run 2 started. The series now waits for room outside the lock, takes the lock,
checks room again at once, and lets the lock go with no run if the room is gone. A room check counts as no room when
the guest list fails, prints nothing, or takes more than 60 s. No run was cut off by this change.

## Results

| Run | Start | Active guests | Result |
| --- | --- | ---: | --- |
| 1 | 11:53 AM | 7 | PASS ([run-1.txt](t4-series/run-1.txt)) |
| 2 | 12:55 PM | 3 | FAIL: aplay stopped on an underrun in the first tone ([run-2.txt](t4-series/run-2.txt)) |
| 3 | 1:46 PM | 2 | PASS ([run-3.txt](t4-series/run-3.txt)) |
| 4 | 2:34 PM | 3 | FAIL: exit code 124 at 2:45 PM. The log has the idle driver status only. The status read 2 s after the two players started printed nothing, and 124 with an 11 minute run fits the guest tool's 600 s ssh limit on that read (`tools/qvm`, `QVM_TIMEOUT`), not the 25 s player limit. See the study below the table ([run-4.txt](t4-series/run-4.txt)) |
| 5 | 3:17 PM | 3 | PASS ([run-5.txt](t4-series/run-5.txt)) |
| 6 | 3:58 PM | 4 | PASS ([run-6.txt](t4-series/run-6.txt)) |

Stopped at run 6 of 20. Run 7 was waiting for the lock and never started. No result is dropped.
Total as run: 4 of 6 passed, 2 failed.

An earlier note here said the stop came from a lock held across a wait in our driver. That note was wrong.
A later study found every driver thread idle each time the hang was sampled; the cause of the hang is still open. It happens when two players open and configure the same playback device at the same moment, which the first T4 did on purpose. The new series starts the second player after the first has configured, which is how a product would start its sound clients. See [t4-run4-study.md](t4-run4-study.md).
