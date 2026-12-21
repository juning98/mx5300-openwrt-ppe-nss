#!/usr/bin/env bash
# Build a self-contained ramdisk. No kernel module is inserted on the host.
set -euo pipefail
[[ $# == 3 && $EUID != 0 ]] || { echo 'initrd.sh EXTRACTED_ROOT TOOLCHAIN NEW_DIR' >&2; exit 2; }
base=$(cd "$(dirname "$0")" && pwd)
export STAGING_DIR="$(realpath "$2")"
cc=("$STAGING_DIR"/*/bin/aarch64-openwrt-linux-musl-gcc)
[[ ${#cc[@]} == 1 && $("$cc" -dumpfullversion) == 15.3.0 ]]
mkdir "$3"
mkdir -p "$3/root"/{dev,proc,sys}
: > "$3/root/mx5300-qemu-only"
test -f "$1/usr/share/mx5300/build"
mkdir -p "$3/root/lib/firmware"
cp "$1/lib/firmware/regulatory.db" "$3/root/lib/firmware/"
cp "$1/lib/modules/7.3.8/nss-wifi-drv.ko" "$3/root/combined.ko"
for module in compat cfg80211 mac80211 qmi_helpers ath11k ath11k_ahb; do
    cp "$1/lib/modules/7.3.8/$module.ko" "$3/root/"
done
"$cc" -static -Os -Wall -Wextra -Werror -s "$base/virt-init.c" -o "$3/root/init"
cd "$3"
find root -exec touch -d @1797092254 {} +
(cd root; find . -print0 | LC_ALL=C sort -z | cpio --null --quiet -o -H newc --owner=0:0 --reproducible) | gzip -n -1 > core.cpio.gz
sha256sum root/*.ko root/init core.cpio.gz
echo 'ARM virt guest only. No disks, no NIC, no NSS hardware.'
