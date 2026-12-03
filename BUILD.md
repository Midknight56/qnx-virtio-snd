# Build and run

| Item | Value |
| --- | --- |
| QNX version | QNX Software Development Platform 8.0 (free QNX Everywhere licence) |
| Target | QEMU, x86_64, the QNX 8.0 quick start image 0.5.0, stock QEMU 8.2.2 on Ubuntu 24.04 |
| Toolchain | qcc (`ntox86_64`), from the SDP |
| Host | Ubuntu 22.04 or 24.04 (WSL2 works) |

## Host packages

Install every package the build, the guests and the full gate use, in one step:

```sh
sudo apt install qemu-system-x86 qemu-utils sshpass python3-pil build-essential curl ffmpeg pulseaudio pulseaudio-utils
```

The gate starts and stops its own guests with `tools/qvm`, a small script in this repo. Point it at the QNX 8.0
quick start output folder, which must contain `ifs.bin` and `disk-qemu`:

```sh
export QVM_IMG=/path/to/output
```

## Steps

1. Install SDP 8.0 and the quick start image for QEMU with the QNX Software Center.
2. `source ~/qnx800/qnxsdp-env.sh`
3. `./scripts/build.sh`
4. `./scripts/gate.sh`

The speech check downloads its samples and speech package once, the first time it runs.

To boot one guest by hand with the sound device, use `./scripts/run-qemu.sh <quick start output folder>`.
