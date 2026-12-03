# Why a QNX guest needs sound

QNX itself tells teams to develop away from the target hardware. Read on 3 Dec 2026 from
https://qnx.software/en/software/products-and-solutions/qnx-accelerate (QNX Accelerate product page).

Quotes, word for word:

- "Minimize hardware dependence: Decouple software under development from the embedded system target hardware."
- "Move your development to the cloud early"

The QNX SDP 8.0 quick start image runs in QEMU. QEMU offers a standard virtio sound device, and SDP 8.0 has no
driver for it, so a QNX guest in QEMU has no sound until this driver is loaded. Car sound features (chimes,
warnings, voice prompts) could not be tested in that guest before.
