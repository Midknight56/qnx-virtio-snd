
## Checkpoint about 2:40 AM, 3 Dec (an earlier note said 3:30 AM; the PC clock read 2:55 AM after it)
- Receipt rule applied (every README and draft number in its linked file); checker now in the hub as tools/presubmit/receipts.py (d79f60a).
- 5-U (chime film scene) sent back as 5-U2: it set the access rule by hand on screen; redo starts from a boot.
- 5-T (chime deadline) NOT merged: 1,000 of 1,000 chimes started, but only 0.2% (quiet) and 7.4% (loaded) within 20 ms,
  because a returned 960 frame period alone takes 20 ms. Also changed the shared interrupt priority outside its brief.
  Pick: hold it; brief 5-T2 (keep the device open, short periods, measure first queued, revert the priority change).
- 5-V started (worker B, high effort): playback end cut at stop, found by lane 2 (916 frames short). Then republish
  _shared/sound and tell lane 2. T2 end tolerance (960 frames) is tightened in the same job.

## Checkpoint 3:00 AM, 3 Dec
- DONE: 5-U merged (chime film scene, started at boot; 12 film tests pass). 5-V merged (drain stop keeps the device
  running 40 ms; alert 13,500 of 13,500 frames, T2 288,000 of 288,000, T2 now allows 0 frames short). Shared driver
  republished at 8a26a7c (hashes match); lane 2 told through the lead. Entry 4 pinned to 8a26a7c.
- RUNNING: 5-T2 (chime speed redo), worker A, worktree _wt/qnx-virtio-snd-5-T.
- OWED, needs machines: whole gate with the chime rows on 8a26a7c or later; strict gate with as few guests as possible
  saved as evidence/gate-strict-<hash>.md; then "entry 5 ready for judging".
- Worker count tonight: Sol given about 37 / passed about 33 / redone 3 (5-U once, 5-T once, earlier 1).
