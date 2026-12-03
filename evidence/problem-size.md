# Why a QNX guest needs sound

QNX itself tells teams to develop away from the target hardware. Read on 3 Dec 2026 from
https://qnx.software/en/software/products-and-solutions/qnx-accelerate (QNX Accelerate product page).

Quotes, word for word:

- "Minimize hardware dependence: Decouple software under development from the embedded system target hardware."
- "Move your development to the cloud early"

The QNX SDP 8.0 quick start image runs in QEMU. QEMU offers the standard virtio sound device, the sound device
made for virtual machines. This entry is a QNX 8.0 driver for it. With the driver loaded, car sound features
(chimes, warnings, voice prompts) play and record in that guest.

## Who uses it and how many cars run QNX

The user is a QNX cluster or infotainment software lead. That person tests chimes, warnings and voice prompts in a
QEMU guest, often in automated test runs, before the car hardware is ready.

How many cars run QNX software, read on 3 Dec 2026 from
https://investingnews.com/qnx-embedded-technology-now-powering-more-than-275-million-vehicles-on-the-road/
(QNX release "QNX Embedded Technology Now Powering More Than 275 Million Vehicles on the Road", ACCESS Newswire,
Waterloo, ON, 16 Dec 2025, as republished by Investing News Network). Quotes, word for word:

- "has confirmed that QNX® software is now embedded in more than 275 million vehicles worldwide"
- "Counterpoint Research determined the volume of vehicles embedded with QNX® software based on the number of QNX® products"

This figure counts cars that run QNX software. It does not count how many teams test in QEMU; no published count of
that was found.

## The 20 ms warning deadline

The 20 ms deadline in the chime test is this entry's own choice. It is not taken from a standard or a QNX document.
