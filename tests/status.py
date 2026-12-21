#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Execute packaged S19, rpcd and ubus with synthetic files. Disposable x86_64 VM only."""
import argparse
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess

HERE = Path(__file__).resolve().parent


def fixtures(dest):
    pressure = """mx_status room 2176 oversize 7 short 2
mx_profile revision 216960 target 1 active 1 fallback 0 tx 32768 main 32 additional 33 ext_start 22 wifi 40960 radio_ack 3 band2 1 detected 1 queue_rc 0 start_rc 0 blocked 0
mx_budget high 67392 low 4352 read_high 67392 read_low 4352 pbuf_bytes 9000000 acked 2198 pbuf_rc 0 prepare_rc 0 set_rc 0 get_rc 0 avail_kib 500000 min_kib 262144
mx_fc radio 0 fc0 32768 fc1 32768 fc2 32768 fc3 32768
mx_fc radio 1 fc0 16384 fc1 16384 fc2 16384 fc3 32768
p0_core format 1 epoch 9 running 1 supported 1 ms 9000
p0_refill sos 0 empty 0 added 0 ceiling 0 ring 0 skb 1 dma 1 slot 0 budget 0
p0_boot pages 2198 allocated 2198 acked 2198 rc 0
p0_n2h seen 900 valid 900 bad 0 shape 0 values 0 version 1 response 5 body 132 wire 172 last_valid 1
p0_payload ms 8900 gap_max 490 total 16384 free 1024 min 64 fail 5000000001 queue_drop 0 retries 0 rx_drop 0
p0_at_rule ip 4 bridge 0 sample 71 age_ms 79 free 7 total 15000 fail 0
"""
    for ip in (4, 6):
        for bridge in (0, 1):
            pressure += (f'p0_rule ip {ip} bridge {bridge} initial 85 recovered 0 again 0 '
                         'other 0 missing 0 ms 8900 sample 71\n')
    for i in range(32):
        pressure += (f'p0_vdev ifn {30+i} generation {17+i} reports 5 ms 8840 gap_max 489 short 0 '
                     f'rx_bytes 1 tx_bytes 2 rcvd 75 enqueue 43 enq_fail 2 desc_fail {5000000123+i} '
                     'hw_full 1 dropped 5 dma_fail 0 exception 0 tso 0 segments 0 check_fail 0\n')
    health = """stats if 203 requested 1 rc 0 response 0 error 0 seen 33 short 0 last_len 2092
mx_soc generation 8 valid 33 full 33 bad 0 last_ms 8999 gap_max_ms 68
mx_post attempted 1 rc 0 size 67392 low 4352 high 67392
"""
    for i in range(4):
        health += f'mx_pool {i} peak 20000 fail {5000000123+i} limit 2 ext_peak 4 ext_fail 3\n'
        health += f'tx_pool {i} used {17000+i} fail 1 limit_drop {i} ext_used 9 ext_fail 0\n'
    dest.mkdir(parents=True)
    (dest / 'pressure').write_text(pressure)
    (dest / 'fallback').write_text(pressure.replace('active 1 fallback 0 tx 32768',
                                                   'active 0 fallback 4 tx 8192')
                                   .replace('pbuf_rc 0', 'pbuf_rc -110'))
    (dest / 'wifili_health').write_text(health)


def check(tmp):
    def read(key):
        obj = json.loads((tmp / (key + '.json')).read_bytes())
        assert obj['monitorVersion'] == 3
        n = obj['nss']
        assert 'census' not in n
        assert not {'peer', 'aggregation'}.intersection(n.get('internalStats', {}))
        assert not {'ddr', 'ocm'}.intersection(n.get('profile', {}))
        return n
    live = read('live')
    assert live['wifiState'] == 'ok' and live['descFail'] == 2
    p, h = live['profile'], live['internalStats']
    assert p['revision'] == 216960 and p['active'] == 1 and p['tx'] == 32768 and p['wifi'] == 40960
    assert p['budget']['acked'] == 2198 and p['budget']['read_high'] == 67392
    assert p['status'] == {'room': 2176, 'oversize': 7, 'short': 2}
    assert p['core']['epoch'] == 9 and p['availableKiB'] == 315392
    assert p['payload']['fail'] == 5000000001 and p['n2h']['last_valid'] == 1
    assert p['ranges'][1]['fc0'] == 16384 and p['ranges'][0]['fc1'] == 32768
    assert len(p['vdevs']) == 32 and p['vdevs'][31]['desc_fail'] == 5000000154
    assert len(p['rules']) == 4 and p['atRule'][0]['age_ms'] == 79
    assert len(h['txPools']) == 4 and h['txPools'][3]['used'] == 17003
    assert h['totals'][3]['fail'] == 5000000126 and h['soc']['full'] == 33
    fallback = read('fallback')['profile']
    assert fallback['active'] == 0 and fallback['tx'] == 8192 and fallback['budget']['pbuf_rc'] == -110
    old = read('legacy')
    assert 'profile' not in old and old['internalStats']['txPools'] == h['txPools']
    for key in ('negative', 'overflow', 'duplicate'):
        assert 'profile' not in read(key) and 'internalStats' not in read(key)
    assert read('timeout')['profile']['queue_rc'] == -110 and read('timeout')['internalStats']['rc'] == -110
    assert 'profile' not in read('truncated') and read('removed')['internalStats'] == h
    print('PASS packaged status API, 32 VDEVs, four pools, 64-bit values, stale and malformed input')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('root', type=Path)
    ap.add_argument('test_root', type=Path, help='new empty path in the disposable VM')
    opt = ap.parse_args()
    src = opt.root.resolve(strict=True)
    if not __debug__ or os.geteuid() == 0 or platform.machine() != 'x86_64':
        raise SystemExit('Run as an unprivileged user in the isolated build VM, with assertions')
    if not (src / 'usr/share/mx5300/build').is_file() or (src / 'dev/mtd0').exists() or (src / 'proc/1').exists():
        raise SystemExit('Use an extracted, trusted R7 root without device or proc mounts')
    out = opt.test_root.resolve()
    shutil.copytree(src, out, symlinks=True)
    fixtures(out / 'tmp/fixture')
    shutil.copyfile(HERE / 'profile-inside.sh', out / 'profile-inside.sh')
    subprocess.run(['sudo', '-n', 'chroot', out, '/bin/sh', '/profile-inside.sh'], check=True, timeout=80)
    check(out / 'tmp')
