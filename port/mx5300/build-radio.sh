#!/usr/bin/env bash
# Rebuild only the matching Backports WLAN stack for an ABI comparison.
# The APK takes ath11k.ko alone. No proprietary WLAN or NSS code is rebuilt.
set -euo pipefail
[[ $# == 5 && $EUID != 0 ]] || { echo "build-radio.sh KERNEL_DIR TOOLCHAIN DRIVER_DIR CACHE NEW_DIR" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
k=$(realpath "$1/linux-7.3.8")
tc=$(realpath "$2")
drivers=$(realpath "$3")
ns="$drivers/combined/package/kernel/nss-wifi-drv/src"
src=$(realpath "$4/backports-7.2.tar.zst")
ow="$root/config/upstream/openwrt-ppe-nss-618dace8.tar.gz"
export LC_ALL=C TZ=UTC ARCH=arm64 SOURCE_DATE_EPOCH=1797092254 STAGING_DIR="$tc"
cc=("$tc"/*/bin/aarch64-openwrt-linux-musl-gcc)
[[ ${#cc[@]} == 1 && $("$cc" -dumpfullversion) == 15.3.0 ]]
export CROSS_COMPILE="${cc%gcc}" CROSS="${cc%gcc}" NO_RENAME=1
export KBUILD_BUILD_USER="" KBUILD_BUILD_HOST="" KBUILD_BUILD_VERSION=0
export KBUILD_BUILD_TIMESTAMP="Sat Dec 12 16:17:34 2026" KBUILD_HAVE_NLS=no
unset KEEP_SYMBOLS KEEP_BUILD_ID KBUILD_MODPOST_WARN KERNELRELEASE
check() { echo "$1  $2" | sha256sum -c -; }
check a60ef26163d6092293eac96ad732576d0238645f2d827e96a61db4b2d9120ada "$ow"
check 1d055680d8d5a1170e0163e47ff0339d9959f1e460439e6bb715e50853c5dbdf "$k/Module.symvers"
check 6ec76a4cb0988b5382b2fc5053610a56ada90b8ef6a5a4f2807cd433badb9454 "$src"
mkdir "$5"
cd "$5"
dest="$PWD"
test -s "$ns/Module.symvers"
mkdir original combined
tar -xf "$ow" openwrt-ppe-nss/package/kernel/mac80211 openwrt-ppe-nss/scripts/strip-kmod.sh
mk="$PWD/openwrt-ppe-nss/package/kernel/mac80211"
tar -xaf "$src"
bp="$PWD/backports-7.2"
d=drivers/net/wireless/ath/ath11k
cd "$bp"
for family in build subsys ath ath5k ath9k ath10k ath11k nss-wifi ath12k rt2x00 mt7601u mwl brcm rtl; do
    for p in "$mk"/patches/"$family"/*.patch; do
        echo "=== ${p##*/}" >> "$dest/patches.log"
        patch --batch --fuzz=0 --no-backup-if-mismatch -p1 -f < "$p" >> "$dest/patches.log" ||
            { tail -25 "$dest/patches.log" >&2; exit 1; }
    done
done
grep -c '^=== ' "$dest/patches.log"
# Match the include removals of package/kernel/mac80211/Makefile Build/Prepare.
mkdir "$dest/excluded"
for path in include/linux/{ssb,bcma,cordic.h,crc8.h,eeprom_93cx6.h,wl12xx.h,mhi.h} \
            include/net/{bluetooth,ieee80211.h} backport-include/linux/bcm47xx_nvram.h; do
    if [[ -e "$path" || -L "$path" ]]; then mv "$path" "$dest/excluded/"; fi
done
echo 'compat-wireless-7.2-20-r0+39027-618dace8e8' > compat_version
cmp include/linux/ath5k_platform.h "$k/include/linux/ath5k_platform.h"
# Minimal subset of the regular IPQ807x build. Reproduce the original
# stripped modules byte for byte before permitting the MX5300 delta.
{
    for opt in CFG80211 MAC80211 QCOM_QMI_HELPERS ATH_CARDS ATH_COMMON ATH11K ATH11K_AHB ATH11K_PCI; do
        echo "CPTCFG_$opt=m"
    done
    for opt in WLAN CFG80211_CERTIFICATION_ONUS MAC80211_RC_MINSTREL MAC80211_RC_MINSTREL_HT \
        MAC80211_RC_MINSTREL_VHT MAC80211_RC_DEFAULT_MINSTREL WLAN_VENDOR_ATH MAC80211_MESH MAC80211_LEDS \
        CFG80211_DEBUGFS MAC80211_DEBUGFS ATH11K_DEBUGFS ATH_USER_REGD ATH_REG_DYNAMIC_USER_REG_HINTS ATH11K_THERMAL; do
        echo "CPTCFG_$opt=y"
    done
} > .config
opts=( ARCH=arm64 CROSS_COMPILE="$CROSS" KLIB_BUILD="$k" MODPROBE=true KLIB="$dest/klib" KERNEL_SUBLEVEL=3
       KBUILD_LDFLAGS_MODULE_PREREQ= KERNELRELEASE=7.3.8 KBUILD_EXTRA_SYMBOLS="$ns/Module.symvers"
       CFLAGS="-I$ns/include -DCONFIG_NSS_WIFI_DRV=1" EXTRA_CFLAGS="-I$bp/include"
       KCFLAGS="-fmacro-prefix-map=$k=../../linux-7.3.8 -fmacro-prefix-map=$bp/= -fno-caller-saves" )
make "${opts[@]}" allnoconfig > "$dest/config.log" 2>&1 || { tail -30 "$dest/config.log"; exit 1; }
grep '^CPTCFG_ATH11K' .config
grep -qx 'CPTCFG_ATH11K_AHB=m' .config
for stage in original combined; do
    out=$dest/$stage
    if [[ $stage = combined ]]; then
        patch --batch --forward --fuzz=0 -p1 < "$here/patches/210-mx5300-ath11k.patch" | tee "$dest/radio-apply.log"
        if grep -Ei 'offset|fuzz' "$dest/radio-apply.log"; then exit 1; fi
    fi
    make "${opts[@]}" -j"${JOBS:-4}" modules > "$out/build.log" 2>&1 ||
        { tail -40 "$out/build.log"; exit 1; }
    if grep -E 'warning:|error:' "$out/build.log"; then exit 1; fi
    cp Module.symvers "$out/"
    for ko in "$d/ath11k.ko" "$d/ath11k_ahb.ko" net/wireless/cfg80211.ko net/mac80211/mac80211.ko compat/compat.ko drivers/net/wireless/ath/ath.ko; do
        cp "$ko" "$out/"
        sh "$dest/openwrt-ppe-nss/scripts/strip-kmod.sh" "$out/${ko##*/}"
    done
    (cd "$out"; sha256sum *.ko | tee modules.sha256)
    "${CROSS}nm" -u "$out/ath11k.ko" | awk '{print $NF}' | sort -u > "$out/imports"
    "${CROSS}readelf" -p .modinfo "$out/ath11k.ko" | grep -E 'depends=|vermagic=|name=ath11k|parm.*mx5300' | sed -E 's/^.*]  //' | sort | tee "$out/abi"
    awk '{print $2}' Module.symvers "$ns/Module.symvers" "$k/Module.symvers" | sort -u > "$dest/symbols"
    comm -23 "$out/imports" "$dest/symbols" > "$out/unresolved"
    test ! -s "$out/unresolved" || { cat "$out/unresolved"; exit 1; }
done
cd "$dest"
cmp original/Module.symvers combined/Module.symvers
cmp original/abi <(grep -v 'mx5300_' combined/abi)
grep -q mx5300_oem_he combined/abi
comm -13 original/imports combined/imports > new-imports
test ! -s new-imports || { cat new-imports; exit 1; }
test "$(grep -c '^=== ' patches.log)" = 353
for mod in ath11k_ahb ath cfg80211 mac80211 compat; do cmp original/$mod.ko combined/$mod.ko; done
check be4345ee7496b64ec6f768ea9a2bf9cf62b5a64f22916ae3a8ce619f3565162c original/ath11k.ko
check 8916fc33748cebee9ed35304f2ed5b9b60022968209a1363d32d8a480e98de79 original/ath11k_ahb.ko
check 3ecb3a6279eb195ab9ebdfb947be52a59cba493437fee1db662024efc5541084 original/cfg80211.ko
check a18d984f16ef05d68deb937c61d7a268b00794115f8ce0829c8a285ab12734a1 original/mac80211.ko
check 8f80e4051aae7a5113937ce7b0721b3ed4198d510d5d523a4aff3acdc21804e4 original/compat.ko
check 691970adb5b07d8a817ec21e87dd412fb96cf4266e93587954f048dac4d57fe5 original/ath.ko
grep -q mx5300_oem_ap combined/abi
grep -aq 'mx5300_r3 eligible_5g' combined/ath11k.ko
if grep -aEq 'mx_flush family|mx_htt messages|mx_wmm pdev' combined/ath11k.ko; then exit 1; fi
echo 'PASS WLAN reference, unchanged exports, no new imports, identical adjacent modules'
