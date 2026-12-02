#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "${BASH_SOURCE[0]}")"
probe="$PWD"

release=6.8.0-31-generic
mkdir -p work
cd work
downloads="$PWD"
kernel_root="$downloads/kernel"
guest_root="$downloads/rootfs"
kernel="$kernel_root/boot/vmlinuz-$release"

fetch_package() {
    local package=$1 archive
    local archives=("${package}_"*.deb)
    if [[ ! -f "${archives[0]}" ]]; then
        apt-get download "$package"
        archives=("${package}_"*.deb)
    fi
    archive=${archives[0]}
    dpkg-deb -x "$archive" "$2"
}

if [[ ! -f "$kernel_root/ready" ]]; then
    fetch_package "linux-image-$release" "$kernel_root"
    fetch_package "linux-modules-$release" "$kernel_root"
    fetch_package "linux-modules-extra-$release" "$kernel_root"
    depmod -b "$kernel_root" "$release"
    touch "$kernel_root/ready"
fi

mkdir -p "$guest_root"/{bin,dev,modules,proc,usr/bin}
fetch_package busybox-static "$downloads/busybox"
cp "$downloads/busybox/usr/bin/busybox" "$guest_root/bin/"
install -m 755 "$probe/guest-init.sh" "$guest_root/init"

aplay=$(command -v aplay)
cp "$aplay" "$guest_root/usr/bin/"
ldd "$aplay" > aplay-libs.txt
if grep -Fq 'not found' aplay-libs.txt; then
    cat aplay-libs.txt >&2
    exit 1
fi
while read -r library; do
    cp -L --parents "$library" "$guest_root/"
done < <(awk '{ for (i = 1; i <= NF; ++i) if ($i ~ /^\//) print $i }' aplay-libs.txt)
cat > "$guest_root/alsa.conf" <<'ALSA'
pcm.tone {
    type hw
    card 0
    device 0
}
ALSA

modprobe -a -i -d "$kernel_root" -S "$release" --show-depends virtio_pci virtio_snd > modules.txt
: > "$guest_root/load-modules.sh"
while read -r action module _; do
    [[ "$action" == insmod ]] || continue
    name=${module##*/}
    if [[ "$name" == *.zst ]]; then
        name=${name%.zst}
        zstd -dc "$module" > "$guest_root/modules/$name"
    else
        cp "$module" "$guest_root/modules/$name"
    fi
    printf '/bin/busybox insmod /modules/%s\n' "$name" >> "$guest_root/load-modules.sh"
done < modules.txt

python3 - "$guest_root/tone.wav" <<'PY'
import math
import struct
import sys
import wave

rate = 48000
with wave.open(sys.argv[1], "wb") as tone:
    tone.setparams((2, 2, rate, 0, "NONE", "NONE"))
    frames = bytearray()
    for i in range(2 * rate):
        sample = round(12000 * math.sin(math.tau * 440 * i / rate))
        frames.extend(struct.pack("<hh", sample, sample))
    tone.writeframes(frames)
PY

(cd "$guest_root"; find . -print0 | cpio --null -o -H newc --quiet | gzip -n) > guest.cpio.gz

rm -f -- out.wav guest.log
qemu-system-x86_64 --version | sed -n '1p'
set -x
if timeout --kill-after=5s 60s qemu-system-x86_64 \
    -nodefaults -accel kvm -m 512 -display none -monitor none -nic none \
    -serial file:guest.log -no-reboot \
    -kernel "$kernel" -initrd guest.cpio.gz -append 'console=ttyS0 quiet' \
    -audiodev wav,id=snd0,path=out.wav,out.frequency=48000,out.channels=2,out.format=s16 \
    -device virtio-sound-pci,audiodev=snd0; then
    set +x
else
    result=$?
    set +x
    tail -30 guest.log >&2 || true
    exit "$result"
fi
tr -d '\r' < guest.log > guest.txt
cat guest.txt
grep -Fxq 'GUEST playback drained' guest.txt
