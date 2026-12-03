| Test | Checks | Result | Active guests at start |
| --- | --- | --- | ---: |
| S0 | Fresh boot and counts | GREEN (vsnd: jacks=0 streams=2 chmaps=0) | 0 |
| T1 | Core and fake device | GREEN | 2 |
| T2 | 440 Hz playback | GREEN | 2 |
| T3 | Six seconds of 440 Hz capture | GREEN. Capture safety waits: 0 (limit 30) | 3 |
| T4 | Two playback clients, volume and mute | GREEN | 5 |
| T5 | Format matrix and repeated use | GREEN. PASS: 1000 open, play, stop and close cycles | 7 |
| T6 | Recovery | GREEN. player kill GREEN, sound restart GREEN, device reset GREEN | 4 |
| T7 | Speech check | GREEN | 6 |

Whole gate on a fresh guest, 3 Dec 2026, 12:46 AM to 1:07 AM, main c51187d (driver with playback counters, 5-Q). Machine label qnx-virtio-snd-g14. Default timing (VSND_STRICT_TIMING not set). The strict timing run is in [gate-strict-quiet.md](gate-strict-quiet.md).

T5 underrun count from its log:
cycles=1000 underruns=0 failed_cycles=0

Total: 8 of 8 rows GREEN; active guests at the start of each row ranged from 0 to 7.
