#!/usr/bin/env bash
# Boot a disposable ARM64 virt guest only, never a board.
set -euo pipefail
[[ $# == 3 && $EUID != 0 ]] || { echo "run-arm.sh VIRT_IMAGE RAMDISK NEW_LOG" >&2; exit 2; }
test ! -e "$3"
timeout 120 qemu-system-aarch64 -machine virt -accel tcg -cpu cortex-a53 -m 512 -smp 2 \
    -display none -no-reboot -nic none -monitor none -kernel "$1" -initrd "$2" \
    -append 'console=ttyAMA0 earlycon=pl011,0x9000000 loglevel=5 panic=1 mx_test=isolated' -serial "file:$3"
test "$(grep -c '^PASS load/unload ' "$3")" = 112
test "$(grep -c '^PASS actual R7 modules ' "$3")" = 5
grep '^R7_ARM_EXIT=0' "$3"
if grep -E 'BUG:|WARNING:|Kernel panic|Oops:|Unknown symbol' "$3"; then exit 1; fi
echo 'PASS isolated NSS and complete wireless module registration'
