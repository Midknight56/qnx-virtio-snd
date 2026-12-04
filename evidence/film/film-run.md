# Film run results, commit 5a8c13f, 4 Dec 2026

One fresh whole test run on QEMU test machines, recorded for the film from 1:03 AM to 1:33 AM. The film's closing table is a summary of this table. Each row's full output is in [film-run](film-run/).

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
| T8 | Warning chimes through a resource manager | GREEN | 1 |
| T10 | Warning chimes within 20 ms | GREEN | 1 |
| T11 | Prepare after drain and drop, mixer off | GREEN | 2 |
