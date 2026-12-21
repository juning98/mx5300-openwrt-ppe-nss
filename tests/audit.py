#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Ensure the reduction in telemetry did not remove the boot and data contracts."""
from pathlib import Path
import argparse
import json
import subprocess

PROJECT = Path(__file__).resolve().parents[1]
JS = Path('www/luci-static/resources/view/status/mx5300.js')
PATCH = PROJECT / 'port/mx5300/patches'


def contains(text, required, removed=()):
    for name in required:
        if name not in text:
            raise ValueError('Missing ' + name)
    for name in removed:
        if name in text:
            raise ValueError('Obsolete ' + name)


def source():
    for f in (PROJECT / 'port/mx5300').glob('*.sh'):
        subprocess.run(['bash', '-n', f], check=True)
    for f in (PROJECT / 'files').rglob('*.json'):
        json.loads(f.read_text())
    contents = '\n'.join(f.read_text() for f in (PROJECT / 'src').glob('*.[ch]'))
    contains(contents, ['room oversize short', 'enq_fail desc_fail hw_full', 'tx_pool',
                        '"wifili_health"', '"wifili_rx"', '"pressure"'],
             ['nss_census', 'wire2092', 'mx_peer', 'mx_agg', 'p0_ddr', 'p0_ocm',
              'fffaPolicyPackets', '"msgs"', '"wifili_start"', 'print_hex_dump'])
    ui = (PROJECT / 'files' / JS).read_text()
    contains(ui, ['poll.add(tick,8)', 'poll.remove(tick)', 'document.hidden',
                  'readTable()', 'getWirelessDevices', 'auto.checked'],
             ['.census', 'h.aggregation', 'h.peer', 'rx.soc10_2092'])
    contains((PATCH / '220-mx5300-ap-be.patch').read_text(),
             ['mx5300_tqm', 'mx5300_r3 eligible_5g 1', 'tx_queue_data2_burst == null'])
    defaults = (PROJECT / 'files/etc/uci-defaults/zz-mx5300').read_text()
    contains(defaults, ['/tmp/mx5300-keep', "nss-wifi.general.firmware='12.5'"],
             ['set network.lan.ipaddr', 'add_list network.lan.ipaddr', 'delete network.lan.ipaddr'])
    print('PASS source contracts and read-only RPC surface')


def after_build(work):
    from layout import layout
    nss, ath, _ = layout(work)
    ring = (nss / 'nss_ring.c').read_text()
    contains(ring, ['nss_mx_receive(', 'skb_record_rx_queue(', 'NSS_MX_H2N_NO_GEN',
                    'nss_lent_claim(', 'nss_pressure_n2h(', 'nss_flow_notify(',
                    'nss_msg_complete(', 'core->status_oversize', 'core->status_short',
                    'nss_wifili_notify(', 'nss_wifili_vdev_notify(', 'core->mx_busy'],
             ['nss_mx_inc(', 'nss_ext_take(', 'nss_msg_seen(', 'nss_msg_census(',
              'core->tx_done', 'core->tx_posted', 'core->rx_iface', 'core->rx_type'])
    hdr = (nss / 'nss_drv.h').read_text()
    contains(hdr, ['NSS_MX_STATUS_WIRE == 2092', 'atomic64_t rx_desync'],
             ['struct nss_msg_seen', 'struct nss_ext_seen', 'struct nss_mx_rx_stats'])
    w = (nss / 'nss_wifili.c').read_text()
    contains(w, ['nss_wifili_peer_stats(soc, ncm, len);', 'soc->desc.link_desc_return',
                 'nss-wifi-drv: radio %u ready', 'p0_vdev ifn', 'mx_pool %u peak',
                 'mx_soc generation', 'nss_wifili_stats_result('],
             ['nss_mx_peer_retry', 'mx_peer reports', 'mx_agg non_amsdu', 'probe_dst'])
    contains((nss / 'nss_flow.c').read_text(), ['v4 rule refused', 'v6 rule refused',
             'nss_flow_alloc_refused(', 'nss_flow_reply_priority('])
    contains((nss / 'nss_msg.c').read_text(), ['wait_for_completion_timeout', 'dev_err_ratelimited'],
             ['nss_msg_trace', 'nss_msg_census', 'nss_msg_seen'])
    contains((nss.parent / 'files/nss-wifi.init').read_text(),
             ['nss-wifi-drv: radio', 'cat "$dir/wifili_start"', 'mx5300_check_instance "$dir"'])
    contains((ath / 'debugfs.c').read_text(), ['"mx5300_tqm"', 'mx5300_r3 eligible_5g %u',
             'ar->mx_be_profile', 'ath11k_nss_host_tx'], ['mx_wmm pdev', 'mx_htt messages', 'mx_flush family'])
    contains((ath / 'dp_rx.c').read_text(), ['skb_headlen(', 'ath11k_dp_htt_get_ppdu_desc('],
             ['mx_tqm', 'mx5300_flush'])
    contains((ath / 'mac.c').read_text(),
             ['ar->mx_be_profile = ath11k_mx5300_soc(ab) && ath11k_mx5300_hk(ab);',
              'ath11k_mx5300_amsdu(', 'ath11k_mx5300_he(', 'ath11k_mx5300_mu_response('],
             ['ar->mx_tqm', 'MX5300 R6 vdev'])
    print('PASS applied NSS, WIFILI, ath11k and S19 code')


def image(root):
    live = root / 'lib/modules/7.3.8'
    contains((live / 'nss-wifi-drv.ko').read_bytes().decode('latin-1'),
             ['mx_status room', 'mx_pool %u peak', 'nss-wifi-drv: radio %u ready',
              'mx_fail linear', 'v4 rule refused', 'v6 rule refused'],
             ['mx_agg non_amsdu', 'mx_peer reports', 'mx_rx q %u', 'nssmsg: '])
    contains((live / 'ath11k.ko').read_bytes().decode('latin-1'),
             ['mx5300_oem_ap', 'mx5300_oem_he', 'mx5300_r3 eligible_5g %u'],
             ['mx_wmm pdev', 'mx_htt messages', 'mx_flush family'])
    contains((root / 'usr/share/ucode/wifi/hostapd.uc').read_text(), ['mx5300_tqm', 'mx5300_r3 eligible_5g 1'])
    contains((root / 'etc/init.d/nss-wifi').read_text(), ['nss-wifi-drv: radio', 'wifili_start', 'mx5300_check_instance'])
    contains((root / JS).read_text(), ['document.hidden', 'poll.remove(tick)'], ['n.census'])
    for name in ('etc/config/network', 'etc/config/wireless', 'etc/nss-wifi.pending',
                 'etc/apk/keys/local-private-key.pem', 'etc/apk/keys/local-public-key.pem'):
        if (root / name).exists():
            raise ValueError('Unexpected image file ' + name)
    for name in ('lib/preinit/81_mx5300_keep', 'etc/uci-defaults/zz-mx5300', 'usr/libexec/rpcd/mx5300',
                 'etc/rc.d/S19nss-wifi', 'etc/rc.d/S99bootcount', 'usr/lib/sqm/hw_ppe.qos'):
        if not (root / name).is_file():
            raise ValueError('Missing image file ' + name)
    print('PASS final image markers, boot protection, config defaults and monitor')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path)
    parser.add_argument('--root', type=Path)
    opt = parser.parse_args()
    source()
    if opt.work:
        after_build(opt.work.resolve(strict=True))
    if opt.root:
        image(opt.root.resolve(strict=True))
