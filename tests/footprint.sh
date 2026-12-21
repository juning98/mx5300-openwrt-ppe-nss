#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Use the ARM64 kernel build system so the ABI and CONFIG options match the driver.
set -euo pipefail
if [[ $# != 3 || $EUID == 0 ]]; then
    echo 'Usage: bash tests/footprint.sh LINUX_BUILD_DIR TOOLCHAIN_ROOT NSS_DRIVER_SRC' >&2
    exit 2
fi
kernel=$(realpath "$1")
export STAGING_DIR="$(realpath "$2")"
src=$(realpath "$3")
test -f "$kernel/include/config/auto.conf"
test -f "$src/nss_drv.h"
cc=("$STAGING_DIR"/*/bin/aarch64-openwrt-linux-musl-gcc)
[[ ${#cc[@]} == 1 && $("$cc" -dumpfullversion) == 15.3.0 ]]
export CROSS_COMPILE="${cc%gcc}" ARCH=arm64
out=$(mktemp -d)
printf 'obj-m += measure.o\nccflags-y += -I%s -I%s/include -DCONFIG_NSS_WIFI_DRV=1\n' "$src" "$src" > "$out/Makefile"
cat > "$out/measure.c" <<'END'
#include "nss_drv.h"
unsigned char measured_nss_core[sizeof(struct nss_core)];
unsigned char measured_h2n[sizeof(struct nss_h2n_ring)];
unsigned char measured_n2h[sizeof(struct nss_n2h_ring)];
unsigned char measured_pressure[sizeof(struct nss_pressure)];
unsigned char measured_h2n_descriptor[sizeof(struct h2n_descriptor)];
unsigned char measured_n2h_descriptor[sizeof(struct n2h_descriptor)];
unsigned char measured_wifili[sizeof(struct nss_wifili_msg)];
END
make -s -C "$kernel" M="$out" measure.o
"${CROSS_COMPILE}nm" -S -t d "$out/measure.o" | awk '/measured_/ {print $4, $2+0}' > "$out/sizes"
cat "$out/sizes"
for expected in 'measured_h2n_descriptor 32' 'measured_n2h_descriptor 32' 'measured_wifili 2096'; do
    grep -Fxq "$expected" "$out/sizes"
done
echo "PASS device-facing sizes. Inspect object in $out for the memory footprint."
