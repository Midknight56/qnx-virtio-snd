# Whole gate on 8c007f3

| Test | Checks | Result | Active guests at start |
| --- | --- | --- | ---: |
| S0 | Fresh boot and counts | GREEN (vsnd: jacks=0 streams=2 chmaps=0) | 0 |
| T1 | Core and fake device | GREEN | 0 |
| T2 | 440 Hz playback | GREEN | 0 |
| T3 | Six seconds of 440 Hz capture | GREEN. Capture safety waits: 0 (limit 30) | 0 |
| T4 | Two playback clients, volume and mute | GREEN | 0 |
| T5 | Format matrix and repeated use | GREEN. PASS: 1000 open, play, stop and close cycles | 0 |
| T6 | Recovery | GREEN. player kill GREEN, sound restart GREEN, device reset GREEN | 0 |
| T7 | Speech check | GREEN | 0 |
| T8 | Warning chimes through a resource manager | GREEN | 0 |
| T10 | Warning chimes within 20 ms | GREEN | 0 |
| T11 | Prepare after drain and drop, mixer off | GREEN | 0 |

Whole gate on a fresh guest on QEMU test machines, 4 Dec 2026, 12:18 AM to 12:49 AM, main 8c007f3, in one timing lock
hold. Guest label vsnd-gate. Default timing (VSND_STRICT_TIMING not set). Active guests on the PC at the start of each
row: 0. Free PC memory at the start: 65 GB. A check read free memory every 20 seconds and would have voided the run
under 12 GB; it did not.

T5 underrun count from its log:
cycles=1000 underruns=0 failed_cycles=0

Total: 11 of 11 rows GREEN.

Since the last whole gate ([1a2f4a0](gate-1a2f4a0.md)) the driver code has not changed. The test changes are the
staggered start of the second player in `tools/check-mixer.sh` ([T4 series 2](t4-series-2.md)) and one change in
`tests/target/t9-chime.sh`: its reboot check no longer fails when the guest closes the connection while it shuts
down, and it still requires the guest to stop.
