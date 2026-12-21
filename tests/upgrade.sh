#!/usr/bin/env bash
# Run on an isolated Linux test VM with qemu-aarch64 binfmt. No device mounts.
# Usage: bash tests/upgrade.sh R6.bin R7.bin new-extract-root
set -euo pipefail
test "$(uname -m)" = x86_64 && test "$EUID" != 0
root=$(cd "$(dirname "$0")/.." && pwd)
here=$(cd "$(dirname "$0")" && pwd)
echo "ec3a0f0e5e2fefdf94d41987a0920acb6ae6edafe67f351043c93c01ee76790f  $1" | sha256sum -c -
tmp=$(mktemp -d)
echo "Disposable test root $tmp"
python3 "$root/scripts/verify.py" "$1" --extract "$tmp/stock" >/dev/null
old=$tmp/stock/root
new=$(realpath "$3")
test -s "$new/usr/share/mx5300/build"
cmp "$old/sbin/sysupgrade" "$new/sbin/sysupgrade"
cmp "$old/lib/upgrade/platform.sh" "$new/lib/upgrade/platform.sh"
for path in "$new" "$old"; do
    test ! -e "$path/dev/mtd0"
    test ! -e "$path/etc/config/network"
done
run_inside() {
    local dst=$1 mode=$2
    cp "$here/upgrade-inside.sh" "$dst/"
    mkdir -p "$dst/tmp" "$dst/proc" "$dst/dev"
    # tar_print_member needs at most 512 zeroes per read. No mknod or mounts.
    truncate -s 4096 "$dst/dev/zero"
    touch "$dst/tmp/.isolated-upgrade-test"
    sudo -n chroot "$dst" /bin/sh /upgrade-inside.sh "$mode"
}
mkdir -p "$old/tmp"
cp "$2" "$old/tmp/candidate.bin"
run_inside "$old" validate
for mode in archive tar clean; do
    dst=$tmp/$mode
    mkdir -p "$dst/tmp"
    cp -a "$new/." "$dst/"
    case "$mode" in
        archive) cp "$old/tmp/settings.tgz" "$dst/sysupgrade.tgz" ;;
        tar) gzip -dc "$old/tmp/settings.tgz" > "$dst/tmp/sysupgrade.tar" ;;
    esac
    if [[ $mode != clean ]]; then
        cp "$old/tmp/expected" "$dst/tmp/"
    fi
    run_inside "$dst" "$mode"
done
printf 'PASS sysupgrade validation, backup, compressed and uncompressed restore, clean installation\n'
