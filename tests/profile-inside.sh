#!/bin/sh
# In an isolated copy of the candidate root only. Fake sysfs, no mounts.
set -e
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
[ -f /tmp/fixture/pressure ] && [ ! -e /dev/mtd0 ] && [ ! -d /proc/1 ] || exit 90
mkdir -p /tmp/sysinfo /tmp/.uci /var/run/ubus /var/lock /proc/net /dev
echo 'linksys,mx5300' >/tmp/sysinfo/board_name
touch /dev/null
echo 'MemAvailable:    315392 kB' > /proc/meminfo
f=/tmp/fixture
n=/sys/kernel/debug/39000000.nss
p=/sys/module/nss_wifi_drv/parameters
mkdir -p "$n" "$p"
echo 1 >"$n/boot"
echo Y >"$p/stats_push"
cp "$f/wifili_health" "$f/pressure" "$n/"
cat >"$n/wifili_rx" <<'EOF'
wifili 203 reports 33
radio0 replenished 301 hw_desc_unavailable 0  pool no_pb 0 alloc 19 alloc_fail 1
vdev if 30 reports 5
  tx rcvd 75 enqueue 43 fail 2 hw_ring_full 1 desc_fail 2 dropped 5
EOF
# Use the candidate init script, both platform wiphys and an unrelated PCI radio.
. /etc/init.d/nss-wifi
PENDING=/tmp/pending
logger() { printf '%s\n' "$*" >>/tmp/logger; }
sync() { :; }
iw() {
    [ "$1" = phy ] && [ "$3" = info ] || return 1
    case "$2" in
        phy10) echo " * $first_mhz MHz [1] (20.0 dBm)" ;;
        phy11) echo " * $second_mhz MHz [149] (20.0 dBm)" ;;
        *) echo ' * 5795 MHz [159]' ;;
    esac
}
platform=/sys/bus/platform/drivers/ath11k/c000000.wifi/ieee80211
mkdir -p "$platform"/phy10 "$platform"/phy11 /sys/bus/pci/drivers/ath10k/0/ieee80211/phy0
echo 10 >"$platform/phy10/index"
echo 11 >"$platform/phy11/index"
echo 0 >/sys/bus/pci/drivers/ath10k/0/ieee80211/phy0/index
param="$p/mx5300_2g"
echo 2 >"$param"
first_mhz=5180;second_mhz=2412
mx5300_set_bands
[ "$(cat "$param")" = 1 ]
first_mhz=2462;second_mhz=5180
mx5300_set_bands
[ "$(cat "$param")" = 0 ]
echo 2 >"$param"
first_mhz=5300;second_mhz=5180
mx5300_set_bands
[ "$(cat "$param")" = 2 ]
first_mhz=2462;second_mhz=5180
uci add_list nss-wifi.general.param='mx5300_2g=1'
echo 1 >"$param"
mx5300_set_bands
[ "$(cat "$param")" = 1 ]
uci revert nss-wifi
mx5300_check_instance "$n"
[ ! -f "$PENDING" ]
sed 's/start_rc 0 blocked 0/start_rc -110 blocked 1/' "$f/pressure" > "$n/pressure"
if mx5300_check_instance "$n"; then exit 6; fi
grep -q 'did not start' "$PENDING"
cp "$f/pressure" "$n/"
echo 'PASS S19 platform-only 2.4 GHz on pdev 0/1, ambiguous bands, manual override and failed-start guard'
# Both commands below run under qemu-user, using only this test root's sockets.
/sbin/ubusd >/tmp/ubus.log 2>&1 &
u=$!
sleep 1
/sbin/rpcd >/tmp/rpcd.log 2>&1 &
r=$!
trap 'kill "$r" "$u" 2>/dev/null || :' EXIT
sleep 2
ubus call mx5300 status >/tmp/live.json
cp "$f/fallback" "$n/pressure"
ubus call mx5300 status >/tmp/fallback.json
# Without a compatible profile, the original 32-bit fields must still work.
mv "$n/pressure" /tmp/old-pressure
grep -E '^(stats |tx_pool )' "$f/wifili_health" >"$n/wifili_health"
ubus call mx5300 status >/tmp/legacy.json
sed 's/acked 2198 /acked -1 /g' "$f/pressure" >"$n/pressure"
sed 's/mx_pool 2/mx_pool 9/' "$f/wifili_health" >"$n/wifili_health"
ubus call mx5300 status >/tmp/negative.json
sed 's/acked 2198 /acked 18446744073709551616 /g' "$f/pressure" >"$n/pressure"
sed 's/tx_pool 2/tx_pool 1/' "$f/wifili_health" >"$n/wifili_health"
ubus call mx5300 status >/tmp/overflow.json
cat "$f/pressure" "$f/pressure" >"$n/pressure"
cat "$f/wifili_health" "$f/wifili_health" >"$n/wifili_health"
ubus call mx5300 status >/tmp/duplicate.json
sed 's/queue_rc 0/queue_rc -110/g' "$f/pressure" >"$n/pressure"
sed 's/requested 1 rc 0/requested 1 rc -110/' "$f/wifili_health" >"$n/wifili_health"
ubus call mx5300 status >/tmp/timeout.json
# Stale fields should never be presented as valid zeroes.
cp "$f/pressure" "$n/pressure"
sed 's/^mx_status .*$/mx_status room 2176 oversize 0/' "$f/pressure" >"$n/pressure"
cp "$f/wifili_health" "$n/"
ubus call mx5300 status >/tmp/truncated.json
printf 'mx_peer reports 10\nmx_agg drop0 999\n' >>"$n/wifili_health"
ubus call mx5300 status >/tmp/removed.json
[ ! -e "$n/wifili_start" ]
echo 'PASS ARM64 rpcd and ubus calls completed'
