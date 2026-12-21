#!/usr/bin/env bash
# Build the frozen upstream module first, then verify the board-specific variant.
set -euo pipefail
[[ $# == 3 && $EUID != 0 ]] || { echo "build-driver.sh KERNEL_DIR TOOLCHAIN NEW_DIR" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
k=$(realpath "$1/linux-7.3.8")
tc=$(realpath "$2")
tarball="$root/config/upstream/openwrt-ppe-nss-618dace8.tar.gz"
export LC_ALL=C TZ=UTC ARCH=arm64 SOURCE_DATE_EPOCH=1797092254 STAGING_DIR="$tc"
cc=("$tc"/*/bin/aarch64-openwrt-linux-musl-gcc)
[[ ${#cc[@]} == 1 && $("$cc" -dumpfullversion) == 15.3.0 ]]
export CROSS_COMPILE="${cc%gcc}" CROSS="${cc%gcc}" NO_RENAME=1
export KBUILD_BUILD_USER="" KBUILD_BUILD_HOST="" KBUILD_BUILD_VERSION=0
export KBUILD_BUILD_TIMESTAMP="Sat Dec 12 16:17:34 2026" KBUILD_HAVE_NLS=no KERNELRELEASE=7.3.8
export KCFLAGS="-fmacro-prefix-map=$k=../linux-7.3.8 -fno-caller-saves"
unset KEEP_SYMBOLS KEEP_BUILD_ID KBUILD_MODPOST_WARN
check() { echo "$1  $2" | sha256sum -c -; }
check a60ef26163d6092293eac96ad732576d0238645f2d827e96a61db4b2d9120ada "$tarball"
check 1d055680d8d5a1170e0163e47ff0339d9959f1e460439e6bb715e50853c5dbdf "$k/Module.symvers"
mkdir "$3"
cd "$3"
pkg=package/kernel/nss-wifi-drv
d=$pkg/src
mkdir original
tar xf "$tarball" --strip-components=1 -C original "openwrt-ppe-nss/$pkg" openwrt-ppe-nss/scripts/strip-kmod.sh
cp -a original combined
patch --batch --forward --fuzz=0 -p1 -d combined < "$here/patches/100-mx5300-nss.patch" | tee nss-apply.log
if grep -Ei 'offset|fuzz' nss-apply.log; then exit 1; fi
cmp "original/$d/include/linux/soc/qcom/nss_wifi.h" "combined/$d/include/linux/soc/qcom/nss_wifi.h"
cmp "original/$pkg/files/nss-wifi.config" "combined/$pkg/files/nss-wifi.config"
awk '{print $2}' "$k/Module.symvers" | sort -u >kernel-symbols
for name in original combined; do
    src=$PWD/$name/$d
    (cd "$name"; find "$pkg" -type f -print0 | sort -z | xargs -0 sha256sum) >"$name/sources.sha256"
    bash -n "$name/$pkg/files/nss-wifi.init"
    sh -n "$name/$pkg/files/nss-wifi.init"
    make -C "$k" -j"${JOBS:-4}" M="$src" modules > "$name/build.log" 2>&1 ||
        { tail -40 "$name/build.log" >&2; exit 1; }
    if grep -E 'warning:|error:' "$name/build.log"; then exit 1; fi
    ko="$name/nss-wifi-drv.ko"
    cp "$src/nss-wifi-drv.ko" "$ko"
    sh original/scripts/strip-kmod.sh "$ko"
    "${CROSS}readelf" -p .modinfo "$ko" | grep -E 'depends=|vermagic=|name=nss_wifi_drv|parm.*mx5300' > "$name/abi"
    "${CROSS}nm" -u "$ko" | awk '{print $NF}' | sort -u > "$name/imports"
    cmp original/"$d"/Module.symvers "$src/Module.symvers"
    comm -23 "$name/imports" kernel-symbols > "$name/unresolved"
    test ! -s "$name/unresolved" || { cat "$name/unresolved"; exit 1; }
    grep -Fq 'vermagic=7.3.8 SMP preempt mod_unload aarch64' "$name/abi"
    grep -Fq 'depends=nf_conntrack' "$name/abi"
    if [[ $name == original ]]; then
        check c11745988278396d37f7a5318675ca792020ee7e665c4e65c83e36ef7eee1593 "$ko"
    else
        grep -q 'mx5300_oem' "$name/abi"
        grep -q 'mx5300_2g' "$name/abi"
        if grep -q 'mx5300_trial\|mx5300_match_radio' "$name/abi"; then exit 1; fi
        comm -13 original/imports "$name/imports" > "$name/new-imports"
    fi
    (cd "$name" && sha256sum -c --quiet sources.sha256)
    wc -c "$ko"
    sha256sum "$ko"
    echo "PASS $name clean build, all symbols resolved and original exports"
done
grep -aq 'mx_fail linear' combined/nss-wifi-drv.ko
grep -aq 'reply_prio %u' combined/nss-wifi-drv.ko
if grep -aEq 'mx_rx q %u|mx_peer reports|mx_agg non_amsdu|nssmsg: |nss-wifi-drv: radio %u rxdma' combined/nss-wifi-drv.ko; then exit 1; fi
echo 'PASS NSS upstream reference, exports, symbol resolution and profile markers'
