#!/bin/bash
set -euo pipefail
fetch() {
  git init -q "$1"
  git -C "$1" fetch --depth=1 "https://github.com/$2.git" "$3"
  git -C "$1" checkout -q FETCH_HEAD
}
fetch qemu AnyLaySys/qemu-gzvm a52ea0dbe9d4b11d087e5321b9850fb7a7d47a26
fetch vnc LibVNC/libvncserver 9b54b1ec32731bd23158ca014dc18014db4194c3
api=35
test -x "$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android${api}-clang"
sed -i "s/^apiLevel=.*/apiLevel=$api/" qemu/build.sh
cmake -S vnc -B vncout -G Ninja -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake" \
 -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-${api} -DCMAKE_BUILD_TYPE=Release -DBUILD_SHARED_LIBS=OFF -DCMAKE_POSITION_INDEPENDENT_CODE=ON \
 -DWITH_{EXAMPLES,TESTS,WEBSOCKETS,TIGHTVNC_FILETRANSFER,IPv6,OPENSSL,GNUTLS,ZLIB,LZO,JPEG,PNG,SASL,GCRYPT}=OFF
cmake --build vncout --target vncserver -j2
export alsDir=$PWD/staging
mkdir -p "$alsDir/app/src/main"
patch -F0 -d qemu -p0 < gzvm/gpu.patch
cp gzvm/dew-vnc.c qemu/ui/
sed -i "1i system_ss.add(files('dew-vnc.c'))" qemu/ui/meson.build
sed -i '/qemu_display_init(ds, \&dpy);/a\    { extern void dew_vnc_init(void); dew_vnc_init(); }' qemu/system/vl.c
sed -i "s/-mcpu=oryon-1/-march=armv8-a/g; /^qemuCFlags=/s|=\"|=\"-I$PWD/vnc/include -I$PWD/vncout/include |; /^qemuLdFlags=/s|\"$| $PWD/vncout/libvncserver.a\"|" qemu/build.sh
bash qemu/build.sh
out=qemu/build/out/qemu-gzvm
cp gzvm/start.sh "$out/"
strings "$out/qemu-system-aarch64" | grep 'DEW_VNC_PASSWORD'
strings "$out/qemu-system-aarch64" | grep -Fx virtio-gpu-pci
tar czf gzvm-vnc.tar.gz -C qemu/build/out qemu-gzvm
sha256sum gzvm-vnc.tar.gz > gzvm-vnc.tar.gz.sha256
