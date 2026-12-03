# Build and run

| Item | Value |
| --- | --- |
| QNX version | QNX Software Development Platform 8.0 (free QNX Everywhere licence) |
| Target | QEMU, x86_64, the QNX 8.0 quick start image 0.5.0, stock QEMU 8.2.2 on Ubuntu 24.04 |
| Toolchain | qcc (`ntox86_64`), from the SDP |
| Host | Ubuntu 22.04 or 24.04 (WSL2 works) |

## Guest setup

Install the packages for running guests.

```sh
sudo apt install qemu-system-x86 qemu-utils sshpass python3-pil
```

Set `QVM_IMG` to the QNX 8.0 quick start output folder. It must contain
`ifs.bin` and `disk-qemu`.

```sh
export QVM_IMG=/path/to/output
```

## Steps

1. Install SDP 8.0 and the quick start image for QEMU with the QNX Software Center.
2. `source ~/qnx800/qnxsdp-env.sh`
3. `./scripts/build.sh`
4. `./scripts/run-qemu.sh <path to the quick start image's output folder>`
5. `./scripts/gate.sh`

The full gate also records and checks audio on the host, and its speech check downloads its samples and speech
package once. Install these first:

```sh
sudo apt install build-essential curl ffmpeg pulseaudio pulseaudio-utils
```
