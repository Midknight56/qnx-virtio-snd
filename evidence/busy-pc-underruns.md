# Underruns on a busy PC (3 Dec 2026)

Inside the QEMU emulator on a shared desktop PC, with other projects' guests running. These are counts of our own
driver's playback underruns (times the device ran out of data).

## Strict gate at 45c668c, 1:23 AM to 1:40 AM (stopped after T5)

| Test | Checks | Result | Active guests at start |
| --- | --- | --- | ---: |
| S0 | Fresh boot and counts | GREEN (vsnd: jacks=0 streams=2 chmaps=0) | 9 |
| T1 | Core and fake device | GREEN | 8 |
| T2 | 440 Hz playback | GREEN | 9 |
| T3 | Six seconds of 440 Hz capture | GREEN. Capture safety waits: 2 (limit 30) | 11 |
| T4 | Two playback clients, volume and mute | RED (exit 1) | 10 |
| T5 | Format matrix and repeated use | RED (exit 1) | 10 |

T5 cycle run lines from its log:

```text
Cycle run active guests at start: 11
cycles=1000 underruns=7 failed_cycles=0
FAIL: strict timing requires zero cycle underruns
Cycle run active guests at end: 8
```

T4 log tail:

```text
vsnd-info 0.1 playback device=0 channels=1..2 rates=8000..192000 rate_mask=0x1fef format_mask=0x404 clients=2 slots=64
vsnd-info 0.1 counters submitted=126 returned_ok=124 returned_error=0 dma_interrupts=124 prepares=1 bytes_submitted=774144 device_rate=48000 period_bytes=6144 period_frames=768 buffer_frames=2304
aplay: xrun:1700: fatal underrun: No error
aplay: xrun:1700: fatal underrun: No error
```

## T4 alone, before (c51187d) and after (main at 45c668c), one fresh guest each, about 2:00 AM to 2:20 AM

| Round | Build | Result | Active guests | Fatal underrun lines |
| --- | --- | --- | ---: | ---: |
| 1 | c51187d | GREEN | 9 | 0 |
| 1 | main | RED | 11 | 2 |
| 2 | c51187d | RED | 12 | 1 |
| 2 | main | RED | 13 | 0 |
| 3 | c51187d | GREEN | 12 | 0 |
| 3 | main | GREEN | 11 | 0 |

Round 2 after stopped after the first status line, with 13 guests up, so it says nothing about playback.
Both builds underran in some rounds once 9 to 13 guests shared the PC. The strict run with 0 to 2 guests passed all 8 rows: [strict run](gate-strict-quiet.md).
