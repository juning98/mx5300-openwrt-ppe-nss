#!/usr/bin/env bash
# Run under an unprivileged Linux user on a case-sensitive filesystem.
set -euo pipefail
export LC_ALL=C TZ=UTC SOURCE_DATE_EPOCH=1797092254
umask 022
here=$(cd "$(dirname "$0")" && pwd)
project=$(cd "$here/../.." && pwd)
cache=$(realpath "${CACHE:-$project/cache}")
dest=${OUT:-$project/output/MX5300-216960-R7}
[[ ! -e "$dest" ]] || { echo 'OUT must be a new directory' >&2; exit 2; }
test "$(id -u)" != 0
mkdir -p "$project/.build"
work=$(mktemp -d "$project/.build/oem-XXXXXXXX")
export TMPDIR="$work"
echo "Build directory: $work"
echo "6ec76a4cb0988b5382b2fc5053610a56ada90b8ef6a5a4f2807cd433badb9454  $cache/backports-7.2.tar.zst" | sha256sum -c -
python3 "$project/scripts/inputs.py" "$cache"
ib=$work/ib
mkdir -p "$ib" "$work"/{bin,info}
tar -xaf "$cache/imagebuilder-ipq807x-6m-kernel.tar.zst" --strip-components=1 -C "$ib"
if ! command -v bc >/dev/null; then
    mkdir "$work/host-bin"
    printf '#!/bin/bash\nexec %q "$@"\n' "$ib/staging_dir/host/bin/bc" > "$work/host-bin/bc"
    chmod 755 "$work/host-bin/bc"
    export PATH="$work/host-bin:$PATH"
    bc --version
fi
tc="${TOOLCHAIN:-$work/tc}"
if [[ -z "${TOOLCHAIN:-}" ]]; then
    mkdir "$tc"
    tar -xaf "$cache"/openwrt-toolchain-qualcommax-ipq807x_gcc-15.3.0_musl.Linux-x86_64.tar.zst --strip-components=1 -C "$tc"
    mkdir -p "$tc/usr/include"
fi
tc=$(realpath "$tc")
kernel="${KERNEL_DIR:-$work/kernel}"
if [[ -z "${KERNEL_DIR:-}" ]]; then
    linux="${LINUX_TAR:-$cache/linux-7.3.8.tar.xz}"
    test -f "$linux" || { echo 'Missing locked linux-7.3.8.tar.xz. See BUILD.md for the offline cache.' >&2; exit 1; }
    bash "$project/scripts/prepare-nss-kernel.sh" "$linux" "$tc" "$kernel"
fi
kernel=$(realpath "$kernel")
drivers="$work/drivers"
bash "$here/build-driver.sh" "$kernel" "$tc" "$drivers" | tee "$work/info/driver.log"
bash "$here/build-radio.sh" "$kernel" "$tc" "$drivers" "$cache" "$work/radio" | tee "$work/info/radio.log"
cp "$work/radio/backports-7.2/.config" "$work/info/backports.config"
cp "$work/radio/new-imports" "$work/info/radio-new-imports.txt"
cp -R "$project/files" "$project/src" "$work/"
mkdir -p "$dest"
dest=$(realpath "$dest")
cd "$ib"
mkdir -p tmp
make info > "$work/profiles.txt"
grep -A4 '^linksys_mx5300:' "$work/profiles.txt" | grep 'SupportedDevices: linksys,mx5300'
grep -qx 'CONFIG_ATH11K_NSS_WIFI=y' .config
grep -qx 'CONFIG_KERNEL_DEBUG_FS=y' .config
python3 "$project/scripts/check-apks.py" "$ib" "$cache/signed" "$cache/extra"
staging_dir/host/bin/apk --keys-dir "$ib/keys" verify "$cache/ppenss.adb"
cp "$cache"/extra/*.apk packages/
cp -R "$work/files" files
find files -type d -exec chmod 755 {} +
find files -type f -exec chmod 644 {} +
chmod 755 files/etc/uci-defaults/* files/lib/preinit/81_mx5300_keep
mkdir -p files/usr/libexec/rpcd
plugin=files/usr/libexec/rpcd/mx5300
flags=(-Wall -Wextra -Werror -Os -static -s -mcpu=cortex-a53 -fno-ident)
STAGING_DIR=$tc "$tc"/*/bin/aarch64-openwrt-linux-musl-gcc "${flags[@]}" -o "$plugin" "$work/src/mx5300.c"
chmod 755 "$plugin"
file "$plugin"
qemu-aarch64 "$plugin" list | grep -F '{"status":{},"table":{}}'
# Keep the OpenWrt user feeds, replace only the incompatible target feed.
repo=files/etc/apk/repositories.d
mkdir -p "$repo"
python3 - "$project/config/inputs.json" "$repo/distfeeds.list" <<'PY'
import sys, pathlib, json
feeds = [json.load(open(sys.argv[1]))["ppenss.adb"]["url"]]
feeds += ["https://downloads.openwrt.org/snapshots/packages/aarch64_cortex-a53/"+f+"/packages.adb"
          for f in ["base","luci","packages","routing","telephony","video"]]
pathlib.Path(sys.argv[2]).write_text("\n".join(feeds)+"\n")
PY
find files -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
# The builder ships LibreSSL, whose built-in path points at its CI host.
# Keep its defaults for local signing, without OpenSSL 3 providers.
export OPENSSL_CONF="$work/libressl.cnf"
printf '%s\n' '[req]' 'default_md = sha256' > "$OPENSSL_CONF"
# apk records the archive size in the target's installed database. A fresh
# ephemeral fixed-width signature and an uncompressed local APK keep that
# size reproducible. SquashFS still compresses all installed files as usual.
test ! -e keys/local-private-key.pem
test ! -e keys/local-public-key.pem
(
    umask 077
    staging_dir/host/bin/openssl genrsa -out keys/local-private-key.pem 3072
    staging_dir/host/bin/openssl rsa -in keys/local-private-key.pem -pubout -out keys/local-public-key.pem
) 2>"$work/local-signing.log" || { tail "$work/local-signing.log" >&2; exit 1; }
make -s _check_keys
python3 "$here/make-apk.py" "$ib" "$drivers" "$work/info"
make image EXTRA_IMAGE_NAME=216960-r7 PROFILE=linksys_mx5300 PACKAGES="$(xargs < "$project/config/packages.txt")" \
    FILES="$ib/files" BIN_DIR="$work/bin" > "$work/make.log" 2>&1 || {
        tail -70 "$work/make.log"; exit 1;
    }
fw=("$work"/bin/*-linksys_mx5300-squashfs-sysupgrade.bin)
staging_dir/host/bin/apk --keys-dir "$ib/keys" verify "$ib/packages/packages.adb"
[[ ${#fw[@]} = 1 && -s $fw ]]
staging_dir/host/bin/fwtool -i "$work/fwtool.json" "$fw"
python3 "$project/scripts/verify.py" "$fw" --extract "$work/inspect" >"$work/validation.json"
python3 "$project/scripts/check-root.py" "$work/inspect/root" "$work/bin" "$ib/files"
grep -Fx 'kmod-ath11k - 7.3.8.7.2-r25' "$work"/bin/*.manifest
grep -Fx 'wifi-scripts - 1.0-r7' "$work"/bin/*.manifest
grep -Fx 'kmod-ath11k-ahb - 7.3.8.7.2-r20' "$work"/bin/*.manifest
grep -Fx 'kmod-nss-wifi-drv - 7.3.8-r6' "$work"/bin/*.manifest
(cd "$work/inspect/root" && sha256sum -c "$work/info/package.sha256")
echo "b00607d0000bfa6ec81cded9e9e0a9f58d5beb2c16b48df2ef4776c4cf915ce4  $work/inspect/root/lib/firmware/qca-nss0-retail-12.5.bin" | sha256sum -c -
cmp "$work"/radio/combined/ath11k.ko "$work"/inspect/root/lib/modules/7.3.8/ath11k.ko
for same in ath11k_ahb ath cfg80211 mac80211 compat; do
    cmp "$work/radio/original/$same.ko" "$work/inspect/root/lib/modules/7.3.8/$same.ko"
done
cmp "$drivers"/combined/nss-wifi-drv.ko "$work"/inspect/root/lib/modules/7.3.8/nss-wifi-drv.ko
test -f "$work"/inspect/root/lib/preinit/81_mx5300_keep
test ! -e "$work"/inspect/root/etc/config/network
test ! -e "$work"/inspect/root/etc/apk/keys/local-public-key.pem
test ! -e "$work"/inspect/root/etc/apk/keys/local-private-key.pem
test ! -e "$work"/inspect/root/etc/nss-wifi.pending
test -s "$work"/inspect/root/usr/share/mx5300/build
grep -Fq 'mx5300_check_instance "$dir"' "$work"/inspect/root/etc/init.d/nss-wifi
cp -a "$work"/info/. "$dest/"
cp "$fw" "$work"/bin/*.manifest "$work"/{validation.json,fwtool.json} "$dest/"
cp .config "$dest/ib.config"
cp "$work/make.log" "$dest/build.log"
cp "$work/bin/profiles.json" "$dest/profiles.build.json"
cd "$dest"
sha256sum "$(basename "$fw")" | tee SHA256SUMS
cat validation.json
