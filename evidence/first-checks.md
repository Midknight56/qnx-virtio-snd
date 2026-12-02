# First checks, entry 5 (summary; full results in `first-checks/`)

| Check | Result | What it changes |
| --- | --- | --- |
| 5-C1 libhyp finds the device | PASS. Modern virtio 1.x device, `jacks=0 streams=2 chmaps=0`. Works with `libhypS.a` and `libhyp.a`; needs `-lpci` and level 1 thread I/O permission (`ThreadCtl`) before discovery. | Keep plan decision 2 (QNX's own library). No own transport needed. |
| 5-C4 QEMU pacing (source of v8.2.2 and v10.1.2) | PASS. A tx buffer returns when the host audio layer has taken all its bytes. No period or XRUN events. Stream 0 plays, stream 1 captures. Formats S8, U8, S16, U16, S32, U32, FLOAT; 14 rates 5512 to 384000 Hz. On 8.2.2 `PCM_INFO` reports only the header length as used, though the data is written. | Plan decision 3 holds: pace by returned buffers only. Do not wait for period events. Parse `PCM_INFO` from our buffer after checking status, not from the used length. Capture buffers need a full period plus the status record. |
| 5-C2 wav backend records a guest | running | |
| 5-C3 io-snd takes a card with no mixer | running | |
