#!/bin/sh
set -e
export PATH=/usr/sbin:/usr/bin:/sbin:/bin
[ -f /tmp/.isolated-upgrade-test ] && [ ! -e /dev/mtd0 ] && [ ! -d /proc/1 ] || exit 90
mode=$1
mkdir -p /tmp/sysinfo /tmp/.uci /var/run/ubus /var/lock /proc/sys/net/ipv6
echo 'linksys,mx5300' >/tmp/sysinfo/board_name
echo 'Linksys MX5300' >/tmp/sysinfo/model
touch /dev/null /proc/mtd /proc/cmdline
echo 'ubi0:rootfs / squashfs ro 0 0' >/proc/mounts
[ ! -e /etc/config/network ]
if [ "$mode" = validate ]; then
    /bin/board_detect
    /bin/config_generate >/tmp/generate.log
    /bin/sh /etc/uci-defaults/zz-mx5300
    uci -q delete network.globals.mx5300_defaults
    uci -q delete firewall.nss_wifi_flowtable || :
    touch /etc/config/wireless
    uci batch <<'EOF'
set network.lan.ipaddr='192.0.2.1/24'
set network.lan.ip6assign='60'
set network.wan.proto='pppoe'
set network.wan.username='SYNTHETIC_ONLY'
set network.wan.mtu='1492'
set network.wan6.reqprefix='56'
set dhcp.lan.start='42'
set dhcp.lan.limit='25'
set firewall.@defaults[0].flow_offloading_hw='0'
set firewall.@defaults[0].flow_offloading='0'
set wireless.radio0='wifi-device'
set wireless.radio0.type='mac80211'
set wireless.radio0.band='5g'
set wireless.lab='wifi-iface'
set wireless.lab.ssid='MX-TEST-SYNTHETIC'
set wireless.lab.device='radio0'
set nss-wifi.general.offload='1'
set nss-wifi.general.firmware='12.5'
set sqm.@queue[0].enabled='1'
set system.@system[0].hostname='synthetic-router'
commit
EOF
    for name in network dhcp firewall wireless nss-wifi sqm system; do
        sha256sum "/etc/config/$name"
    done > /tmp/expected
    grep -q '^export SAVE_CONFIG=1' /sbin/sysupgrade
    /sbin/sysupgrade -T /tmp/candidate.bin </dev/null
    SAVE_CONFIG=1 /usr/libexec/validate_firmware_image /tmp/candidate.bin >/tmp/result
    cat /tmp/result
    for key in valid allow_backup tests.fwtool_device_match; do
        [ "$(jsonfilter -i /tmp/result -e "@.$key")" = true ]
    done
echo 'PASS R6 sysupgrade -T for linksys,mx5300 with default keep settings'
    echo linksys,mx4200v1 > /tmp/sysinfo/board_name
    if /sbin/sysupgrade -T /tmp/candidate.bin </dev/null >/tmp/wrong.log 2>&1; then exit 11; fi
    grep -F 'Device linksys,mx4200v1 not supported' /tmp/wrong.log
    echo linksys,mx5300 > /tmp/sysinfo/board_name
    /sbin/sysupgrade -b /tmp/settings.tgz </dev/null
    tar tzf /tmp/settings.tgz >/tmp/list
    for name in network dhcp wireless firewall nss-wifi sqm system; do grep -qx "etc/config/$name" /tmp/list; done
    if grep -Eq 'nss-wifi-drv.ko|ath11k.ko|init.d/nss-wifi|libexec/rpcd/mx5300|status/mx5300.js' /tmp/list; then exit 12; fi
    echo 'PASS synthetic settings backup contains all seven UCI files, no driver/plugin/view'
    exit 0
fi
. /lib/functions.sh
. /lib/functions/preinit.sh
boot_hook_init preinit_main
boot_hook_init preinit_mount_root
boot_hook_init initramfs
. /lib/preinit/80_mount_root
. /lib/preinit/81_mx5300_keep
. /lib/preinit/82_config_generate
[ "$preinit_main_hook" = 'do_mount_root mx5300_mark_restored do_config_generate' ]
# Do not mount or touch block devices. Restore and generate with the image's own code.
mount_root() { return 0; }
set +e
boot_run_hook preinit_main
set -e
if [ "$mode" = clean ]; then
    [ ! -e /tmp/mx5300-keep ]
    fresh_lan="$(uci -q get network.lan.ipaddr)"
    [ -n "$fresh_lan" ]
else
    [ -e /tmp/mx5300-keep ]
    ! uci -q get network.globals.mx5300_defaults
fi
for file in 90-nss-wifi-flowtable 99-flow-offload zz-mx5300; do
    /bin/sh "/etc/uci-defaults/$file"
done
uci commit
if [ "$mode" = clean ]; then
    [ "$(uci -q get network.lan.ipaddr)" = "$fresh_lan" ]
    [ "$(uci -q get network.wan.proto)" = dhcp ]
    [ "$(uci -q get firewall.@defaults[0].flow_offloading_hw)" = 1 ]
    [ "$(uci -q get nss-wifi.general.offload)" = 1 ]
    [ "$(uci -q get nss-wifi.general.firmware)" = 12.5 ]
    [ "$(uci -q get network.globals.mx5300_defaults)" = 1 ]
    echo 'PASS clean setup still installs defaults'
else
    sha256sum -c /tmp/expected
    if uci -q get firewall.nss_wifi_flowtable; then exit 13; fi
    [ "$(uci -q get network.wan.proto)" = pppoe ]
    [ "$(uci -q get wireless.lab.ssid)" = 'MX-TEST-SYNTHETIC' ]
    echo "PASS $mode restore without mx5300_defaults: network, dhcp, firewall, wireless, nss-wifi, sqm, system identical"
fi
