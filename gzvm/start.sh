#!/system/bin/sh
set -eu
cd "$(dirname "$0")"
D=${1:-/data/local/tmp/als/qemu-gzvm}
export DEW_VNC_PASSWORD=$(od -An -N4 -tx1 /dev/urandom | tr -d ' \n')
[ ${#DEW_VNC_PASSWORD} -eq 8 ] || exit 1
echo "AVNC 127.0.0.1:5900 password: $DEW_VNC_PASSWORD"
exec ./qemu-system-aarch64 -M virt -accel gzvm -cpu host -smp 1 -m 1024 \
 -display none -bios "$D/edk2-aarch64-gzvm.fd" -serial mon:stdio \
 -device virtio-gpu-pci,romfile="$D/efi-virtio.rom" \
 -device virtio-keyboard-pci -device virtio-tablet-pci \
 -drive file="$D/cirros.raw",format=raw,if=none,id=boot \
 -device virtio-blk-pci,drive=boot
