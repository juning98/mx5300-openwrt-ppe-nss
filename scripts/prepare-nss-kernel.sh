#!/usr/bin/env bash
# Offline x86_64 build host only. Rebuild the kernel and symbol tables for
# module verification in a new directory. Does not generate a flash image.
set -euo pipefail
[[ $# == 3 && $EUID != 0 ]] || { echo 'Usage: bash scripts/prepare-nss-kernel.sh LINUX_TAR_XZ TOOLCHAIN NEW_DIR' >&2; exit 2; }
export LC_ALL=C TZ=UTC ARCH=arm64 SOURCE_DATE_EPOCH=1797092254
root=$(cd "$(dirname "$0")/.." && pwd)
src=$root/config/upstream/openwrt-ppe-nss-618dace8.tar.gz
cfg=$root/patches/optional/kernel-7.3.8.set
linux=$(realpath "$1")
export STAGING_DIR="$(realpath "$2")"
cc=("$STAGING_DIR"/*/bin/aarch64-openwrt-linux-musl-gcc)
[[ ${#cc[@]} == 1 && $("$cc" -dumpfullversion) == 15.3.0 ]]
export CROSS_COMPILE="${cc%gcc}"
export KBUILD_BUILD_USER="" KBUILD_BUILD_HOST="" KBUILD_BUILD_VERSION=0
export KBUILD_BUILD_TIMESTAMP="Sat Dec 12 16:17:34 2026" KBUILD_HAVE_NLS=no
export KCFLAGS="-fno-caller-saves" KERNELRELEASE=7.3.8
jobs=${JOBS:-4}
check() { echo "$1  $2" | sha256sum -c -; }
check 92e118f37ec9971bb20f91144cc5907fac4af7899f60109681ce2462e0e22eec "$linux"
check a60ef26163d6092293eac96ad732576d0238645f2d827e96a61db4b2d9120ada "$src"
check 3cc913577dadaeefc37b9f77956ec4b7e7b83c203fd01bfb0263b471011b7242 "$cfg"
abi=$(grep '=[ym]' "$cfg" | sort | md5sum | cut -d' ' -f1)
[[ $abi == b05d84a481f849a01d2ccf3d0fbe986a ]]
echo "OpenWrt kernel configuration ID $abi"
mkdir "$3"
cd "$3"
tar xf "$src"
tar xf "$linux"
k=$PWD/linux-7.3.8
(
    cd openwrt-ppe-nss
    cp -a target/linux/generic/files/. target/linux/qualcommax/files/. "$k/"
    for p in generic/backport generic/pending generic/hack qualcommax/patches; do
        scripts/patch-kernel.sh "$k" "target/linux/$p-7.3" >>../patches.log 2>&1 ||
            { tail -n 20 ../patches.log >&2; exit 1; }
    done
)
echo "Kernel patches $(grep -c '^Applying' patches.log)"
cp "$cfg" "$k/.config"
cp "$cfg" "$k/.config.set"
for target in olddefconfig modules_prepare vmlinux modules; do
    echo "Building $target"
    make -j"$jobs" -C "$k" "$target" > "$target.log" 2>&1 ||
        { tail -n 40 "$target.log" >&2; exit 1; }
    tail -n 2 "$target.log"
done
test -s "$k/Module.symvers"
echo "Built $(find "$k" -name '*.ko' | wc -l) kernel modules. Kernel symbol table ready."
