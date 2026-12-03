# T4 series 2: second player starts after the first has configured

Plan, written 3 Dec 2026 before the first run, on the commit that adds this file.

## Why the method changed

The first series ([t4-series.md](t4-series.md)) started both players at the same moment. A later study found that
start can hang. It does not involve our driver: at the hang every driver thread was idle. It happens when two players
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

| Run | Start | Active guests | Result |
| --- | --- | ---: | --- |
