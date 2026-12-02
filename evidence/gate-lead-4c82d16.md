| Test | Checks | Result | Active guests at start |
| --- | --- | --- | ---: |
| S0 | Fresh boot and counts | GREEN (vsnd: jacks=0 streams=2 chmaps=0) | 8 |
| T1 | Core and fake device | GREEN | 4 |
| T2 | 440 Hz playback | GREEN | 4 |
| T3 | Six seconds of 440 Hz capture | GREEN. Capture safety waits: 0 (limit 30) | 4 |
| T4 | Two playback clients, volume and mute | GREEN | 5 |
| T5 | Format matrix and repeated use | GREEN. PASS: 1000 open, play, stop and close cycles | 6 |
| T6 | Recovery | GREEN. player kill GREEN, sound restart GREEN, device reset GREEN | 5 |
| T7 | Speech check | GREEN | 4 |
