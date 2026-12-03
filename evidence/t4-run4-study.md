# T4 run 4 study: a lock held across a wait

Started 3 Dec 2026 after T4 series run 4 stopped with exit code 124. Every step ran on its own guest,
qnx-virtio-snd-g52, outside the timing lock, with the same sound device as T4 (a wav file output in QEMU).

## Study 1, 3:43 PM to 4:09 PM, commit c448d0f, 7 guests, 38 GB free

The guest repeated the start of T4 20 times: two `aplay --fatal-errors` players on `pcmPreferredp` (960 frame
period, 3840 frame buffer), then the driver status read (`vsnd-info`) 2 s later. A status read that took more than
10 s counted as a hang, and the guest then saved every thread state with `pidin`.
Script: [study-1-guest.sh](t4-run4-study/study-1-guest.sh). Output: [study-1.txt](t4-run4-study/study-1.txt).

| Repeat | Status read | Players |
| --- | --- | --- |
| 1 | done in 1 s | one player exit 1 (same shape as T4 run 2) |
| 2 to 4 | done in 1 s | both exit 0 |
| 5 to 20 | hung over 10 s | still running after 25 s |

Thread states at the first hang, repeat 5:

- Both players and the status read wait for a reply from the sound manager process (REPLY).
- In that process, thread 12 waits for mutex 0x5a3d16eff0 (MUTEX), owned by thread 13.
- Thread 13 waits on condition variable 0x5a3d16bcd0 (CONDVAR) while it still owns that mutex.
- Thread 11 waits on condition variable 0x5a3d16bcc8.
- The two condition variables are 8 bytes apart. In our driver, `hw->control_wake` and `hw->stream_wake` sit next to
  each other in `src/qnx/card.c`.

A wait that never ends while a lock is held stops every later call into our driver. The players and the status read
never finish. The T4 series was stopped at run 6 for this reason; see [t4-series.md](t4-series.md).

## Study 2

Running: stop at the first hang, save a core of the process, and read every thread's stack against our driver's
debug symbols.
