| Test | Checks | Result | Active guests at start |
| --- | --- | --- | ---: |
| S0 | Fresh boot and counts | GREEN (vsnd: jacks=0 streams=2 chmaps=0) | 3 |
| T1 | Core and fake device | GREEN | 3 |
| T2 | 440 Hz playback | GREEN | 3 |
| T3 | Six seconds of 440 Hz capture | GREEN. Capture safety waits: 0 (limit 30) | 3 |
| T4 | Two playback clients, volume and mute | GREEN | 3 |
| T5 | Format matrix and repeated use | GREEN. PASS: 1000 open, play, stop and close cycles | 3 |
| T6 | Recovery | GREEN. player kill GREEN, sound restart GREEN, device reset GREEN | 3 |
| T7 | Speech check | GREEN | 3 |
| T8 | Warning chimes through a resource manager | GREEN | 3 |
| T10 | Warning chimes within 20 ms | GREEN | 3 |
| T11 | Prepare after drain and drop, mixer off | GREEN | 3 |

Whole gate on a fresh guest, 3 Dec 2026, 8:29 AM to 8:58 AM, main 1a2f4a0. Guest label vsnd-gate. Default timing (VSND_STRICT_TIMING not set). Active guests on the PC at the start of each row: 3.

T5 underrun count from its log:
cycles=1000 underruns=0 failed_cycles=0

Total: 11 of 11 rows GREEN.

## Earlier whole gates on the same commit

Kept for the record. Neither is counted as the passing run.

| Start | Guests at row starts | Result | Red row and cause |
| --- | --- | --- | --- |
| 4:50 AM | 7 to 12 | 10 of 11 | T4: `aplay: xrun:1700: fatal underrun`. The driver counted 0 errors (submitted=127, returned_ok=125, returned_error=0). |
| 5:58 AM | 8 to 12 | 10 of 11 | T3: the host test could not start its sound server, because a server left running by another test held the same session name. Not a driver result. T3 alone passed after that server was stopped (288,000 of 288,000 frames). |

## T4 alone on 1a2f4a0

| Runs | Passed | Guests at start | Misses |
| ---: | ---: | --- | --- |
| 15 | 14 | 9 to 14 | 1, at 12 guests: the same client underrun |

T4 passed in 16 of 18 runs on this commit (15 alone, 3 in whole gates). Both misses came at 9 or more guests.
