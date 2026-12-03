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

## Results

Not run yet.
