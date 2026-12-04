# Event queue buffers, 4 Dec 2026

## The rule

Virtio 1.2 cs01, section 5.14.5.1, Driver Requirements: Device Initialization
([specification](https://docs.oasis-open.org/virtio/virtio/v1.2/cs01/virtio-v1.2-cs01.html)):

> The driver MUST populate the event queue with empty buffers of at least the struct virtio_snd_event size.
> The driver MUST NOT put a device-readable buffers in the event queue.

A review found that the driver set up the event queue but posted no buffers to it. That was true, and it is now fixed.

## The change

At start up, after the device is ready, the driver posts up to 8 empty buffers of 8 bytes each (the size of one
event) to the event queue, all device writable, and tells the device. On each interrupt it reads every buffer the
device has returned, checks the event code, counts it, and posts the same buffer again. A device reset takes back
every buffer, and the next start up posts them again. No playback or capture path depends on events: both follow
their own used rings, as before. [Driver source](../src/qnx/card.c)

## What tests it

QEMU 8.2.2, the tested host, sends no events: its event queue handler only logs that it is not implemented
(`hw/audio/virtio-snd.c`, tag v8.2.2). So the path that reads an event is checked by the host test, and the guest
checks that the buffers are posted.

| Check | Result | Output |
| --- | --- | --- |
| Host test, before the change | Fails: no event buffers posted at start up | [before](eventq/host-test-before.txt) |
| Host test, after the change | Passes: buffers posted at start up, each event read and its buffer returned, an unknown code counted and its buffer returned, buffers posted again after a reset | [after](eventq/host-test-after.txt) |
| S0 on a fresh guest | `vsnd: event buffers=8` | [S0](gate-d4cf49d/S0.txt) |
| Whole gate | 11 of 11 GREEN | [Whole gate](gate-d4cf49d.md) |

The S0 row now also requires the `vsnd: event buffers=` line with a count of 1 or more. That is the one change to a
test row; all other rows are unchanged.
