#!/usr/bin/env bash
set -o pipefail
cd /root/g510-ubports/kernel

MAKE_ARGS=(
  O=out ARCH=arm64
  CC=clang LD=ld.lld AR=llvm-ar NM=llvm-nm
  OBJCOPY=llvm-objcopy OBJDUMP=llvm-objdump STRIP=llvm-strip
  CLANG_TRIPLE=aarch64-linux-gnu- CROSS_COMPILE=aarch64-linux-gnu-
  KCFLAGS="-Wno-error"
)

if [ ! -f out/.config ] || [ "${RECONFIG:-0}" = "1" ]; then
  make "${MAKE_ARGS[@]}" g510_defconfig < /dev/null
  make "${MAKE_ARGS[@]}" olddefconfig < /dev/null
fi

grep -E "^CONFIG_(MACH_MT6765|MTK_LCM|CUSTOM_KERNEL_LCM|TOUCHSCREEN_NT36xxx_HOSTDL_SPI|MT6370_PMU_CHARGER|MT6370_PMU_BLED|MT6370_PMU_DSV|TCPC_MT6370|MTK_CW2015_SUPPORT|MTK_GPU_SUPPORT|MTK_GPU_VERSION|MTK_COMBO_CHIP_CONSYS_6765|USB_CONFIGFS_F_HID|LTO_NONE)=" out/.config
echo "=== STARTING 12-THREAD KERNEL BUILD ==="
make -j12 "${MAKE_ARGS[@]}" Image.gz modules < /dev/null 2>&1 | tee /root/g510-ubports/build.log
rc=${PIPESTATUS[0]}
echo "BUILD_EXIT=$rc"
exit "$rc"
