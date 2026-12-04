# Virtio Sound Driver: design

The driver connects the QNX sound service, `io-snd`, to the virtio sound device on the virtual PCI bus. It loads as
one card DLL (`sndrv-ctrl-virtio_snd.so`) from one config file, `conf/io_snd_virtio.conf`.

## Layers

| Part | Job |
| --- | --- |
| `src/core` | Plain C11. The wire records, request builders, reply checks and the state of each stream. A Linux host test drives it with a fake device. |
| `src/qnx/transport_hyp.c` | Finds the PCI device, negotiates features, sets up the four queues and attaches the interrupt. |
| `src/qnx/card.c` | The card: control requests, stream registration, reset and unload. |
| `src/qnx/pcm_play.c`, `pcm_cap.c` | Playback and capture streams. |
| `src/qnx/mixer.c` | Volume and mute for the software mixer. |
| `tools/vsnd-info.c` | Status tool: the device offer, the card state, clients and playback counters. |
| `scripts`, `tests` | Build, deploy to a guest, the gate and its tests. |

## Discovery and queues

The driver asks for thread I/O privilege, then uses `libhyp` and `libpci` to find the modern PCI device. It accepts
only the version 1 feature bit and checks the result. One consistent config read gives the jack, stream and channel
map counts. The driver sets up the four queues in order: control requests, device events, playback and capture. At start up it
posts up to 8 empty device writable event buffers, reads each event the device returns and posts its buffer again
([event queue](evidence/eventq.md)); on QEMU 8.2.2, the tested host, the device sends none. Each control
reply starts with a status. A sample transfer ends with a status and a latency. [Virtio sound specification, section 5.14](https://docs.oasis-open.org/virtio/virtio/v1.2/cs01/virtio-v1.2-cs01.html)

## Interrupts and threads

The device interrupt is attached with `InterruptAttachEvent` and delivered as a pulse with priority inheritance to a
private channel. One interrupt thread receives the pulse, reads the device status and wakes the stream that has
returned buffers. The playback worker waits on that wake and also rechecks every 1 ms while running, because a shared
interrupt can miss a wake. The capture pump is woken the same way. Control requests wait for their reply with a
deadline and return `ETIMEDOUT` or `EPROTO` on failure.

## Playback and capture

1. Query each stream and offer only what the device lists: signed 16 or 32 bit little endian samples, one or two
   channels and the listed rates.
2. Allocate the sample ring from the sound service's DMA pool (`below4G`, 500 KiB). The ring holds a whole number of
   equal periods and at least 3 of them.
3. Set parameters, prepare, then start. Playback keeps up to 2 periods in flight and queues a period only after the
   application has filled it, so a stream end never plays stale data. A spare ring slot keeps the device and the
   application apart.
4. On each returned buffer, advance the position modulo the ring, call `dma_interrupt()` and queue the next filled
   period. Capture validates the returned byte count before it reports progress.
5. On stop, stop queueing, send stop and release, and take back returned buffers without moving the stream position.
   A late completion carries its old ticket and cannot move a new stream.

Channel maps for mono and stereo are registered, so direct S16 and mono work with the software mixer turned off.

## Mixer

The default config uses the sound service's software mixer with a 16 ms setting, so two programs can play at once.
`src/qnx/mixer.c` adds volume and mute. With the mixer off, `io-snd` hands the driver 48000 Hz for 8000, 16000 and
32000 Hz input and 44100 Hz for 11025 and 22050 Hz input.

## Reset and unload

On a device reset or card unload: stop capture while control requests still work, reset the device, then free our own
memory. `io-snd` owns the registered PCM and frees it. After a reset the driver negotiates again, rebuilds the queues
and queries the streams before it accepts a new transfer. The recovery test kills a player, restarts the sound service
and resets the device, and checks playback after each.

## Card calls that capture uses

```c
/* The one lock that serializes all transport access. */
pthread_mutex_t *vsnd_card_transport_mutex(struct vsnd_transport *transport);
/* Send one PCM control request (SET_PARAMS, PREPARE, START, STOP, RELEASE) and wait for its status. */
int vsnd_card_pcm_control(struct vsnd_transport *transport, uint32_t stream,
                          enum vsnd_request code, const struct vsnd_params *params);
/* The interrupt thread calls it when the capture queue returns buffers. */
void vsnd_capture_wake(struct vsnd_capture *capture);
```

Capture holds the transport lock through each control reply. Playback uses the same lock for its own requests.

## Build and test

```bash
source ~/qnx800/qnxsdp-env.sh
scripts/build.sh
make -C tests/host test
scripts/gate.sh
```

S0 boots a fresh guest and checks the device counts. T1 to T7 cover the core, playback, capture, mixing, repeated use
and formats, recovery and speech.
