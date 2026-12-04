# T4 series 2: second player starts after the first has configured

Plan, written 3 Dec 2026 before the first run, on the commit that adds this file.

## Why the method changed

The first series ([t4-series.md](t4-series.md)) started both players at the same moment. A later study found that
start can hang. Every driver thread was idle each time the hang was sampled; the cause is still open. It happens when two players
open and configure the same playback device at the same moment, which the first T4 did on purpose. See
[t4-run4-study.md](t4-run4-study.md). This series starts the second player after the first has configured, which is
how a product would start its sound clients. The first series keeps its place and its 6 runs.

## Method

- Test: `tests/target/t4.sh`. The only change is in `tools/check-mixer.sh`, which only T4 uses. The guest starts the
  first `aplay --fatal-errors` player, reads the driver status until it shows one client and a nonzero submitted
  count, then starts the second player. If that does not happen within 300 status reads, the run fails with
  "FAIL first player did not start".
- Players, tones, volume and mute steps, the 25 s player limit and the pass checks are unchanged. Any underrun still
  ends the run as a fail.
- `VSND_STRICT_TIMING=1` is set.
- Run count: 20. Every run is kept and counted, pass or fail. No run is dropped or repeated.
- Where: one timing lock hold per run. Room is checked outside the lock, then again at once inside it; with no room the
  lock is let go with no run. Room means 8 or fewer active guests and 16 GB or more free memory. A failed, empty or
  slow (over 60 s) guest list counts as no room. The guest count at the start of each run is written in the table.
- Result line for the README: the series total as run (X of 20), never the passes alone.

## Check before the series, not counted

Run outside the timing lock at 5:33 PM on the change before it was committed, 3 to 5 guests, 42 GB free.

- T4 three times on qnx-virtio-snd-g53: 3 of 3 passed ([1](t4-series-2/precheck-t4-1.txt),
  [2](t4-series-2/precheck-t4-2.txt), [3](t4-series-2/precheck-t4-3.txt)).
- 20 repeats of the staggered start on one guest, qnx-virtio-snd-g52
  ([script](t4-series-2/precheck-loop-guest.sh), [output](t4-series-2/precheck-loop.txt)): status read done in 1 s
  20 of 20, no hang. The first player was ready after 1 or 2 status reads. In 3 of 20 repeats a player still stopped
  with exit 1 (repeats 3, 4 and 5), the same shape as run 2 of the first series. That fail is not about the start
  order and stays under study.

## Results

| Run | Start | Active guests | Result | Log |
| --- | --- | ---: | --- | --- |
| 1 | 5:58 PM | 2 | PASS | [run 1](t4-series-2/run-1.txt) |
| 2 | 6:01 PM | 3 | PASS | [run 2](t4-series-2/run-2.txt) |
| 3 | 6:04 PM | 3 | PASS | [run 3](t4-series-2/run-3.txt) |
| 4 | 6:38 PM | 0 | PASS | [run 4](t4-series-2/run-4.txt) |
| 5 | 11:43 PM | 2 | PASS | [run 5](t4-series-2/run-5.txt) |
| 6 | 11:45 PM | 2 | PASS | [run 6](t4-series-2/run-6.txt) |
| 7 | 11:47 PM | 2 | PASS | [run 7](t4-series-2/run-7.txt) |
| 8 | 11:49 PM | 2 | PASS | [run 8](t4-series-2/run-8.txt) |
| 9 | 11:51 PM | 2 | PASS | [run 9](t4-series-2/run-9.txt) |
| 10 | 11:53 PM | 2 | PASS | [run 10](t4-series-2/run-10.txt) |
| 11 | 11:55 PM | 2 | PASS | [run 11](t4-series-2/run-11.txt) |
| 12 | 11:57 PM | 2 | PASS | [run 12](t4-series-2/run-12.txt) |
| 13 | 11:59 PM | 2 | PASS | [run 13](t4-series-2/run-13.txt) |
| 14 | 12:01 AM | 2 | PASS | [run 14](t4-series-2/run-14.txt) |
| 15 | 12:03 AM | 2 | PASS | [run 15](t4-series-2/run-15.txt) |
| 16 | 12:05 AM | 2 | PASS | [run 16](t4-series-2/run-16.txt) |
| 17 | 12:07 AM | 2 | PASS | [run 17](t4-series-2/run-17.txt) |
| 18 | 12:09 AM | 2 | PASS | [run 18](t4-series-2/run-18.txt) |
| 19 | 12:12 AM | 2 | PASS | [run 19](t4-series-2/run-19.txt) |
| 20 | 12:14 AM | 0 | PASS | [run 20](t4-series-2/run-20.txt) |

20 of 20 passed, all on main commit c627440, on QEMU test machines, one timing lock hold each. Runs 1 to 4 ran on
3 Dec from 5:58 PM. Runs 5 to 20 ran from 11:43 PM to 12:15 AM on 4 Dec. Between run 4 and run 5 the series was held
with no run going: first for other use of the PC, then for a 30 minute run of another test, then for low PC memory.
No run was voided, dropped or repeated. From run 5 on, a check read free memory every 20 seconds during each run and
would have voided it under 12 GB; it never did.

## Study 5: does the player exit need two players?

The pre-check above saw a player stop with exit 1 in 3 of 20 repeats. Study 5 asked if that needs two players. On one
guest, outside the timing lock, at 6:02 PM on 3 Dec with 2 active guests: phase A played one player 15 times; phase B
played two players 15 times with the same staggered start as this series.

| Phase | Players | Runs | Player exit 1 |
| --- | ---: | ---: | ---: |
| A | 1 | 15 | 0 |
| B | 2, staggered | 15 | 0 |

The exit did not come back in these 30 tries or in the 20 counted runs above. Its cause is still unknown, so this
is not proof it is gone. [Study 5 output](t4-series-2/study-5.txt)
