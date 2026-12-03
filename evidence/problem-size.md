# Why a QNX guest needs sound

QNX itself tells teams to develop away from the target hardware. Read on 3 Dec 2026 from
https://qnx.software/en/software/products-and-solutions/qnx-accelerate (QNX Accelerate product page).

Quotes, word for word:

- "Minimize hardware dependence: Decouple software under development from the embedded system target hardware."
- "Move your development to the cloud early"

The QNX SDP 8.0 quick start image runs in QEMU. QEMU offers the standard virtio sound device, the sound device
made for virtual machines. This entry is a QNX 8.0 driver for it. With the driver loaded, car sound features
(chimes, warnings, voice prompts) play and record in that guest.
