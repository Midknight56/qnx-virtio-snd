# Whole gate on d4cf49d (event queue buffers)

| Test | Checks | Result | Active guests at start |
| --- | --- | --- | ---: |
| S0 | Fresh boot and counts | GREEN (vsnd: jacks=0 streams=2 chmaps=0) | 2 |
| T1 | Core and fake device | GREEN | 2 |
| T2 | 440 Hz playback | GREEN | 2 |
| T3 | Six seconds of 440 Hz capture | GREEN. Capture safety waits: 0 (limit 30) | 2 |
| T4 | Two playback clients, volume and mute | GREEN | 2 |
| T5 | Format matrix and repeated use | GREEN. PASS: 1000 open, play, stop and close cycles | 2 |
| T6 | Recovery | GREEN. player kill GREEN, sound restart GREEN, device reset GREEN | 2 |
| T7 | Speech check | GREEN | 2 |
| T8 | Warning chimes through a resource manager | GREEN | 2 |
| T10 | Warning chimes within 20 ms | GREEN | 2 |
| T11 | Prepare after drain and drop, mixer off | GREEN | 0 |

Whole gate on a fresh guest on QEMU test machines, 4 Dec 2026, 2:11 AM to 2:41 AM, branch fix/eventq at d4cf49d, in
one timing lock hold. Guest label vsnd-gate. Default timing (VSND_STRICT_TIMING not set). Free PC memory at the
start: 63 GB. A check read free memory every 20 seconds and would have voided the run under 12 GB; it did not.

S0 now also requires the event buffer line. From its output: `vsnd: event buffers=8`.

T5 underrun count from its log:
cycles=1000 underruns=0 failed_cycles=0

Every row matches the previous whole gate on 8c007f3 ([gate-8c007f3](gate-8c007f3.md)): all 11 GREEN there and here.
Each row's full output is in [gate-d4cf49d](gate-d4cf49d/). Commits after d4cf49d change only text and evidence.

Total: 11 of 11 rows GREEN.
