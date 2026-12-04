| Test | Checks | Result | Active guests at start |
| --- | --- | --- | ---: |
| S0 | Fresh boot and counts | GREEN (vsnd: jacks=0 streams=2 chmaps=0) | 2 |
| T1 | Core and fake device | GREEN | 2 |
| T2 | 440 Hz playback | GREEN | 2 |
| T3 | Six seconds of 440 Hz capture | GREEN. Capture safety waits: 0 (limit 30) | 2 |
| T4 | Two playback clients, volume and mute | GREEN | 2 |
| T5 | Format matrix and repeated use | GREEN. PASS: 1000 open, play, stop and close cycles | 2 |
| T6 | Recovery | GREEN. player kill GREEN, sound restart GREEN, device reset GREEN | 0 |
| T7 | Speech check | GREEN | 0 |

Run on QEMU test machines with VSND_STRICT_TIMING=1 (any underrun fails) in a quiet window, 2 Dec 7:05 PM to 7:23 PM, commit 0da62ab (driver code as published at 4c82d16).

Total: 8 of 8 rows passed with strict timing; active guests at the start of each row ranged from 0 to 2.
