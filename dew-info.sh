#!/system/bin/sh
echo '--- input ---'
grep '^N: Name=' /proc/bus/input/devices
for n in /sys/bus/spi/devices/* /sys/bus/i2c/devices/*-0014 /sys/bus/i2c/devices/*-005d; do
 [ -L "$n/driver" ] || continue
 echo "$n: $(readlink "$n/driver")"
done
echo '--- display ---'
cd /proc/device-tree || exit 1
for f in compatible chosen/atag,videolfb-lcmname; do
 [ -r "$f" ] && tr '\000' '\n' < "$f"
done
for f in chosen/atag,videolfb-* reserved-memory/*fb*/reg reserved-memory/*frame*/reg reserved-memory/*disp*/reg; do
 [ -r "$f" ] || continue
 echo "$f"; od -An -tx1 "$f" | head -3
done
for f in /sys/class/graphics/fb0/{name,stride,virtual_size,bits_per_pixel}; do
 [ -r "$f" ] && echo "$f: $(cat "$f")"
done
exit 0
