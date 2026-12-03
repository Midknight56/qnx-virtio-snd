# Warning chimes

`chimed` keeps the virtio sample playback device open through `libasound`.
The resource manager gives it a device path, `/dev/chime`. The native
message channel uses the local name `chimed`. Both accept the same three requests.

```sh
printf '%s\n' ding > /dev/chime
chime warn
chime seatbelt
```

| Request | Pattern |
| --- | --- |
| `ding` | 880 Hz for 200 ms |
| `warn` | 1100 Hz for 160 ms, a 100 ms gap, 660 Hz for 200 ms |
| `seatbelt` | Four 550 Hz tones of 200 ms each, with 120 ms gaps |

The playback thread uses `SCHED_FIFO` at priority 40. It keeps the stream
prepared and writes silence between chimes. Each block holds 240 frames,
or 5 ms at 48 kHz. The thread writes at most three blocks ahead of the
device. A new request replaces the previous tone at the next block the
service writes. The request reply means the service accepted the request.
If several requests arrive before the thread can write a new block, only
the newest starts.

The service log is `/var/log/chimed.log`. Each event includes a request
number, pattern, and `CLOCK_MONOTONIC` reading in nanoseconds. `arrived`
marks receipt. `written` marks the first full block written to the stream.
`first_queued` and `first_return` mark the service's first observation of
the device queueing and returning that block. `played` marks the first block
played. `finished` marks the end of playback. `superseded` marks an older
request the service replaced. `stopped` marks playback that ended early.

Native clients can send the fixed size `struct chime_message` in
[`chime.h`](chime.h) using `name_open` and `MsgSend`. The device accepts a
single pattern name per write with an optional trailing newline.

## Install on the quick start guest

Build with `scripts/build.sh` from the project directory, then run
`scripts/deploy.sh GUEST --chime` and reboot the guest with its disk intact.
The install adds `conf/start_chimed.sh` to the quick start boot sequence.
It starts the virtio sound service, waits for the playback node with a
timeout, and assigns playback to group 51700. The playback nodes allow
owner and group access only. The warning image uses direct playback
without the software mixer. `chimed` registers its two request paths,
then drops to user and group 51700 before opening the device. Reserve
these IDs for the service. The system administrator retains access.

Run `bash tests/target/t9-chime.sh GUEST` to check a fresh guest. This test
starts the guest, installs the service, and boots it again using the same
disk. Use an unused guest name. The recording and the service log are
saved under `build/`.
