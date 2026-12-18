#!/bin/bash
set -euo pipefail
base=$PWD
r=$PWD/results
mkdir -p "$r"
rev=46fb4c9be100f0ed27a98c022346bc2d833d1299
git init -q common
cd common
for i in 1 2 3; do
  git -c http.version=HTTP/1.1 fetch -q --depth=1 https://android.googlesource.com/kernel/common "$rev" && break
  sleep 5
done
git checkout -q --detach "$rev"
test "$(git rev-parse HEAD)" = "$rev"
patch -F0 -d drivers/clk/mediatek -p0 < "$base/clocks/sparse.patch"
# Built-in experimental MT6768 providers. Modules never reach the device image,
# so the clock and power-domain drivers are linked into vmlinux (module_init
# runs at device_initcall). Stock DTS compatibles are used; unverified.
mkdir -p "$base/common/drivers/clk/mediatek" "$base/common/drivers/soc/mediatek"
cp "$base"/clocks/{dew-clocks.c,tables.inc,top.inc,provider.inc,mt6768-clk.h} "$base"/common/drivers/clk/mediatek/
cp "$base"/scpsys/{dew-scpsys.c,mt6768-power.h} "$base"/common/drivers/soc/mediatek/
sed -i '1i obj-y += dew-clocks.o' "$base/common/drivers/clk/mediatek/Makefile"
sed -i '1i obj-y += dew-scpsys.o' "$base/common/drivers/soc/mediatek/Makefile"
# Experimental MT6768 compatibles mapped to nearest Common data; not device-verified.
sed -i '/mediatek,mt8192-i2c/a\	{ .compatible = "mediatek,mt6768-i2c", .data = \&mt8192_compat },' drivers/i2c/busses/i2c-mt65xx.c
sed -i '/mediatek,mt8183-mmc/a\	{ .compatible = "mediatek,mt6768-mmc", .data = \&mt8183_compat},' drivers/mmc/host/mtk-sd.c
patch -F0 -p0 < "$base/pwrap-6768.patch"
patch -F0 -p0 < "$base/wdt-6768.patch"
patch -d drivers/pinctrl/mediatek -p0 < "$base/gpio.patch"
patch -d drivers/pinctrl/mediatek -p0 < "$base/eint-common.patch"
# Built-in MT6768 pinctrl/EINT: external modules are not shipped in boot.
pinctrl_src=$(mktemp -d)
cd "$pinctrl_src"
for f in pinctrl-mt6768.c pinctrl-mtk-mt6768.h; do
  curl -fsSL --retry 3 "https://raw.githubusercontent.com/MiCode/MTK_kernel_device_modules/cc23c641b9a489ec9c26c552953d901782b26365/drivers/pinctrl/mediatek/$f" -o "$f"
done
sha256sum -c "$base/pinctrl.sha256"
patch -p0 < "$base/pinctrl.patch"
patch -p0 < "$base/eint-soc.patch"
cp pinctrl-mt6768.c pinctrl-mtk-mt6768.h "$base/common/drivers/pinctrl/mediatek/"
sed -i '1i obj-y += pinctrl-mt6768.o' "$base/common/drivers/pinctrl/mediatek/Makefile"
mkdir -p "$base/common/drivers/video/fbdev"
cp "$base/dewfb/dew-fb.c" "$base/common/drivers/video/fbdev/"
sed -i '1i obj-$(CONFIG_FB_SIMPLE) += dew-fb.o' "$base/common/drivers/video/fbdev/Makefile"
cd "$base/common"
cp "$base/touch/dew-nvt.c" drivers/input/touchscreen/
echo "obj-y += dew-nvt.o" >> drivers/input/touchscreen/Makefile
export ARCH=arm64 LLVM=-19
make -s kernelversion | tee "$r/version.txt"
grep -Fx 7.3.1 "$r/version.txt"
scripts/kconfig/merge_config.sh -m arch/arm64/configs/gki_defconfig "$base"/{dew,soc,device,port}.config
make olddefconfig </dev/null
cp .config "$r/effective.config"
for f in dew soc device; do
 grep -E '^CONFIG_.*=[ym]$' "$base/$f.config" | grep -vxFf .config > "$r/$f-missing.txt" || true
done
for key in ARM64 ARCH_MEDIATEK ARM64_4K_PAGES ANDROID_BINDER_IPC ANDROID_BINDERFS FB_SIMPLE FRAMEBUFFER_CONSOLE SPI_MT65XX INPUT_TOUCHSCREEN; do grep -Fx "CONFIG_$key=y" .config; done
make -j"$(nproc)" Image.gz 2>&1 | tee "$r/build.log" | tail -50
for init in mt6768_pinctrl_driver_init dew_fb_init dew_validate dew_driver_init dew_nvt_driver_init; do
  grep -E " [tT] ${init}$" System.map || exit 1
done > "$r/builtin-init.txt"
img=arch/arm64/boot/Image
test "$(od -An -tx1 -j56 -N4 "$img" | tr -d ' ')" = 41524d64
gzip -dc "$img.gz" | cmp - "$img"
cp "$img.gz" System.map include/config/kernel.release "$r/"
grep -Fx CONFIG_MODULES=y .config
make -j"$(nproc)" modules 2>&1 | tee "$r/modules.log" | tail -50
cp Module.symvers modules.order "$r/"
while IFS= read -r line; do
  case "$line" in CONFIG_*=m) ;; *) continue ;; esac
  key=${line%=m}
  value=$(grep -m1 "^$key=" .config || true)
  printf '%s\t%s\n' "$key" "${value:-disabled-or-unknown}"
done < "$base/device.config" > "$r/device-module-status.tsv"
sed 's|\.o$|.ko|' modules.order | tar -czf "$r/in-tree-modules.tar.gz" -T -
test -s Module.symvers
test -s modules.order
cd "$r"
sha256sum Image.gz effective.config in-tree-modules.tar.gz Module.symvers >SHA256SUMS
# Compile-only vendor trial, separate from the kernel and in-tree modules.
v=$(mktemp -d)
cd "$v"
curl -fsSL --retry 3 https://raw.githubusercontent.com/MiCode/MTK_kernel_device_modules/cc23c641b9a489ec9c26c552953d901782b26365/drivers/misc/mediatek/wifi_ant_check/wifi_ant_check.c -o wifi_ant_check.c
echo '8b0a491fdcbf023808a26fb71e8aed68adb87e09eaa2b207bd5c68ec2f5da6f3  wifi_ant_check.c' | sha256sum -c -
patch -p0 < "$base/wifi.patch"
echo 'obj-m := wifi_ant_check.o' > Makefile
make -C "$base/common" M="$v" modules 2>&1 | tee "$r/wifi-build.log"
test -s wifi_ant_check.ko
cp wifi_ant_check.ko "$r/"
# Reuse the already verified sources for the standalone compile test.
p=$pinctrl_src
cd "$p"
printf '%s\n' 'obj-m := pinctrl-mt6768.o' 'ccflags-y += -I$(srctree)/drivers/pinctrl/mediatek' > Makefile
make -C "$base/common" M="$p" modules 2>&1 | tee "$r/pinctrl-build.log"
test -s pinctrl-mt6768.ko
cp pinctrl-mt6768.ko "$r/"
cd "$r"
sha256sum wifi_ant_check.ko pinctrl-mt6768.ko >> SHA256SUMS
# MiCode cc23c641b9a489ec9c26c552953d901782b26365 clock tables, not a boot driver.
grep '^CONFIG_' "$base/port.config" | while IFS='=' read -r key requested; do
  grep -m1 "^$key=" effective.config || echo "$key=unavailable"
done > platform-status.txt
make -C "$base/common" M="$base/clocks" modules 2>&1 | tee clocks-build.log
cp "$base/clocks/dew-clocks.ko" .
sha256sum dew-clocks.ko >> SHA256SUMS
make -C "$base/common" M="$base/scpsys" modules 2>&1 | tee scpsys-build.log
cp "$base/scpsys/dew-scpsys.ko" .
sha256sum dew-scpsys.ko >> SHA256SUMS
modinfo dew-scpsys.ko > scpsys-modinfo.txt || true
modinfo dew-clocks.ko > clocks-modinfo.txt || true
sha256sum -c SHA256SUMS
# Build a flashable AK3 zip from the fresh Image.gz (still experimental).
ak="$base/ak"
test -f "$ak/anykernel.sh"
cp Image.gz "$ak/Image.gz"
zipname=dew-7.3.1-A17-AK3-EXPERIMENTAL.zip
rm -f "$r/$zipname"
(cd "$ak" && zip -qr9 "$r/$zipname" . -x '*.git*')
unzip -Z1 "$zipname" > ak-files.txt
if grep -E '(^|/)(dtb|dtbo|.*\.dtbo?)$' ak-files.txt; then exit 1; fi
unzip -p "$zipname" Image.gz | cmp - Image.gz
sha256sum "$zipname" >> SHA256SUMS
sha256sum -c SHA256SUMS
