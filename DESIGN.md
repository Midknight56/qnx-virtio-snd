# Virtio Sound Driver: design

The driver connects the QNX sound manager, `io-snd`, to sound device 25 on the virtual PCI bus. The foundation reads its configuration. The packages below add audio.

## Layers

| Part | Job |
| --- | --- |
| `src/core` | Plain C11. Define the wire records, build requests, check replies and track each stream. Byte fields store the least significant byte first. A Linux test can supply a fake device. |
| `src/qnx` | Load the card, find the PCI device, negotiate features and read its config. Later packages attach interrupts, set up queues and register streams with the sound manager. |
| `conf` and `tools` | Select the card and mixer. The status tool will show the device offer and driver state. |
| `scripts` | Build, boot, load the driver and check the guest log. QEMU sends sound to a file. |

## Discovery and messages

The driver asks for thread I/O level 1. It uses `libhypS.a` and `libpci` to find the modern PCI device. It requests only the version 1 bit and checks the negotiated result. One consistent read yields the jack, stream and channel map counts. Zero jacks and zero maps are valid. The foundation stops here. It does not set DRIVER_OK before the queues exist.

The transport interface hides the PCI library. If another platform needs a different PCI transport, the core can keep the same messages. The four queues carry control requests, device events, playback and capture, in that order. Each control reply begins with a status. A sample transfer ends with status and latency. A transfer header holds just the stream ID. [Virtio sound specification, section 5.14](https://docs.oasis-open.org/virtio/virtio/v1.2/cs01/virtio-v1.2-cs01.html)

## Playback and capture

1. Query the device for each stream. Offer only its supported signed 16 or 32 bit little endian samples, one or two channels and listed rates from 8000 through 192000 Hz.
2. Allocate the sample ring from the sound manager's DMA pool [memory the device can reach]. Use the physical address from the sample buffer. Send whole frames. The ring must contain a whole number of equal periods.
3. Set parameters and prepare. Submit a period with its stream ID and status buffer. Start the stream. The device reads playback data directly. For capture it writes the samples and the status. The driver must validate the returned byte count.
4. On a normal completion, advance the position modulo the ring size, call `dma_interrupt()` and refill. Use one pending period per stream for the initial pump. The reviewed QEMU code reports completions on the used queue. It sends no period events. Never count both an event and a returned buffer for the same period.
5. On stop, cease submitting. Send stop and release. Reclaim returned buffers without reporting playback or capture progress. A late completion carries its old ticket and cannot move the new stream position.

## Mixer and reset

Use the sound manager's software mixer with a 16 ms setting. Package 5 F adds volume and mute if its guest test requires a control. The sample pool uses `below4G`. The config requests 500 KiB. Recheck pool capacity when both streams exist.

On a reset request, stop both pumps. Quiesce callbacks, reset the device and reclaim its pending buffers before freeing memory. Negotiate again, rebuild the queues and query the streams before accepting a new transfer. The recovery test opens the card again in the same sound manager process.

## Card registration

Package 5 D owns the card and both registration calls from it. Package 5 E defines the capture call. Package 5 F defines the mixer call. Each returns zero or a positive error number. The card passes a validated stream offer and keeps the transport alive until the registration is destroyed. The capture call returns its private state through the last argument. The mixer uses the playback PCM [sample device] that the card has already registered.

```c
struct vsnd_capture;
int vsnd_capture_register(struct ado_card *card, struct vsnd_transport *transport,
                          uint32_t stream_id, const struct vsnd_pcm_info *offer,
                          struct vsnd_capture **out);
void vsnd_capture_destroy(struct vsnd_capture *capture);
int vsnd_mixer_register(struct ado_card *card, struct ado_pcm *playback);
```

## Build and test

Run in WSL from this checkout. The build reads the headers and libraries from the installed kit. The driver version callback reports the interface version expected by the sound manager. The status tool reports the project's 0.1 version.

```bash
source ~/qnx800/qnxsdp-env.sh
scripts/build.sh
make -C tests/host foundation
make -C tests/host test
scripts/gate.sh
```

The host suite includes a red placeholder for each unfinished package. S0 uses a fresh named guest. T1 through T7 cover the core, playback, capture, mixing, stress, recovery and speech.

### Card calls that capture needs (added by the lane lead after 5-E)

`src/qnx/pcm_cap.c` calls two functions that the card (`card.c`) supplies. Both are weak links in `pcm_cap.c`, so
the driver loads without them and capture returns ENOSYS until the card has them.

```c
/* The one lock that serializes all transport access. Alive until vsnd_capture_destroy returns. */
pthread_mutex_t *vsnd_card_transport_mutex(struct vsnd_transport *transport);
/* Send one PCM control request (SET_PARAMS, PREPARE, START, STOP, RELEASE) and wait for its status. */
int vsnd_card_pcm_control(struct vsnd_transport *transport, uint32_t stream,
                          enum vsnd_request code, const struct vsnd_params *params);
/* In pcm_cap.c. card_irq calls it on each queue interrupt (weak link in card.c). */
void vsnd_capture_wake(struct vsnd_capture *capture);
```

Capture holds the lock through each control reply. Playback must use the same lock for its own requests.
