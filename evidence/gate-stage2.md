# Stage 2 gate

The driver was built from the source on piece 5 G2. The source base was a1dcc4e.

| Test | Checks | Result |
| --- | --- | --- |
| S0 | Fresh boot and counts | RED (driver deployment incomplete) |
| T1 | Core and fake device | GREEN (proto and stream host suites) |
| T2 | 440 Hz playback | RED (exit 1) |
| T3 | Capture | RED (card integration pending in 5 J) |
| T4 | Two playback clients | RED (mixer pending in 5 F) |
| T5 | Format matrix and repeated use | RED (exit 1) |
| T6 | Recovery | RED (exit 1) |
| T7 | Speech check | RED (exit 1) |
| T5 long | One hour of playback | RED (exit 1) |

Gate exit status 1.

The driver logged `vsnd: stream registration error 89`. Its capture code requires two card functions that are missing from this branch. The whole gate could not reach the guest playback checks on this build.

## Separate playback build

A separate build from 9b46568 on main allowed playback while the capture work is open. No driver source changed in this branch.

| Test | Observed result |
| --- | --- |
| T2 | All five recording checks passed. The file held 287660 of 288000 frames. |
| T5 format check | The direct playback offer listed both formats, one and two channels, and all eight test rates. A signed 16 bit mono file at 48000 Hz could not open the direct stream. |
| T6 player kill | The first play after the forced exit did not complete. The connection closed before the recording could be checked. |
| T6 sound service restart | The next recording passed. It held 287902 of 288000 frames. |
| T6 sound device reset | The device status cleared when the card was removed. The next recording passed with 287916 of 288000 frames. |

The direct format check reported the following line.

```text
aplay: set_params:1465: Unable to install hw params:
```

The full format set, the 1000 cycles and the hour of playback remain unverified. The gaming check reported free when the gate was started.

[Before output](../tests/target/stage2-before.txt)
[Host output](../tests/target/stage2-host-after.txt)
[Gate test output](../tests/target/stage2-gate-after.txt)
[T2 output](../tests/target/stage2-t2-after.txt)
[T6 output](../tests/target/stage2-t6-after.txt)
