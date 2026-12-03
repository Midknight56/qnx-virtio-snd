# Entry 5 whole gate, main ed02686, fresh guest, default timing mode

active=8 head=ed02686
| Test | Checks | Result | Active guests at start |
| --- | --- | --- | ---: |
| S0 | Fresh boot and counts | GREEN (vsnd: jacks=0 streams=2 chmaps=0) | 8 |
| T1 | Core and fake device | GREEN | 8 |
| T2 | 440 Hz playback | GREEN | 8 |
| T3 | Six seconds of 440 Hz capture | GREEN. Capture safety waits: 0 (limit 30) | 8 |
| T4 | Two playback clients, volume and mute | GREEN | 7 |
| T5 | Format matrix and repeated use | GREEN. PASS: 1000 open, play, stop and close cycles | 8 |
| T6 | Recovery | GREEN. player kill GREEN, sound restart GREEN, device reset GREEN | 10 |
| T7 | Speech check | GREEN | 10 |
gate exit=0
qnx-virtio-snd-gate5    inactive 22250 

