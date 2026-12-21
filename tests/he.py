"""Exercise the actual HE helpers with simulated WMI and mac80211 callbacks."""
from pathlib import Path
import os, sys, re, tempfile, subprocess, shutil, hashlib
if not __debug__:
    raise RuntimeError('assertions required')
here = Path(__file__).resolve().parent
work = Path(sys.argv[1]).resolve(strict=True)
from layout import layout
_, bp, tc = layout(work)
mac, core, hdr = [(bp/f).read_text() for f in ('mac.c','core.h','wmi.h')]
def span(text,start,stop):
    assert text.count(start)==1, (start,text.count(start))
    left = text.index(start)
    return text[left:text.index(stop,left)]
def fn(text,start):
    return span(text,start,'\n}')+'\n}\n'
def reverse():
    # Reconstruct the exact upstream plus NSS backports baseline.
    with tempfile.TemporaryDirectory() as tmp:
        st=Path(tmp)/'drivers/net/wireless/ath/ath11k'
        st.mkdir(parents=True)
        locked = {'core.h': 'd2e8a8452b30a8d39b1f0a48da5bc686af2ec0b8e9aa46fe6227c982d60fd4c3', 'debugfs.c': 'c02f111f4a83bfd221e89fabac31940e3d477e66262073d87db58f674dc45f3b', 'dp_rx.c': 'b190911c29f4c7802a9e42dc81c4570e2bd815b96b078212981bbdc74a9a9704', 'hal_tx.c': 'e69f9a7fb77319005d75de8189a31d2a5d80924184639f93e87dd695b7cab74a', 'mac.c': 'f83b4de741442b4119d614a4d1d41b4a353325968251edd18e6b1698fcfe6350'}
        for f in locked:shutil.copy2(bp/f,st/f)
        subprocess.run(['patch','-s','-R','--batch','--fuzz=0','-p1','-i',here.parent/'port/mx5300/patches/210-mx5300-ath11k.patch'],cwd=tmp,check=True)
        for k,sha in locked.items():
            assert hashlib.sha256((st/k).read_bytes()).hexdigest()==sha,k
        return (st/'mac.c').read_text()
stock=reverse()
sounding='static bool ath11k_mac_set_he_txbf_conf('
for name in ['static void ath11k_peer_assoc_h_he(', 'static void ath11k_peer_assoc_h_vht(',
             'static int ath11k_mac_op_conf_tx(', 'static int ath11k_mac_op_set_bitrate_mask(' if 'static int ath11k_mac_op_set_bitrate_mask(' in mac else 'ath11k_mac_op_set_bitrate_mask(struct',
             ]:
    assert fn(mac,name) == fn(stock,name),name
assert '(old_state == IEEE80211_STA_ASSOC' in mac
assert mac.count('ath11k_mx5300_mu_station(arvif, sta,')==2
assert mac.count('ath11k_mx5300_mu_response(arvif, skb);')==1
tx=span(mac,'static void ath11k_mgmt_over_wmi_tx_work(', 'static int ath11k_mac_mgmt_tx(')
assert tx.index('mutex_lock(&ar->conf_mutex)') < tx.index('ath11k_mx5300_mu_response(') < tx.index('ath11k_mac_mgmt_tx_wmi(')
defs=span(core,'struct ath11k_mx5300_mu {','struct ath11k_vif {')
defs+=span(hdr,'#define HE_MODE_SU_TX_BFEE','#define WMI_TXBF_STS_CAP_OFFSET_LSB')
assert 'WMI_VDEV_PARAM_SET_HE_SOUNDING_MODE = 0x87,' in hdr
assert re.search(r'WMI_VDEV_PARAM_PROTOTYPE = 0x8000,\s+WMI_VDEV_PARAM_BSS_COLOR,\s+WMI_VDEV_PARAM_SET_HEMU_MODE,',hdr)
assert 'WMI_VDEV_PARAM_SET_HEMU_MODE' in fn(stock,sounding)
body=span(mac,'static bool ath11k_mx5300_board(', '/* PDEV mode')
body+=span(mac,'/* MX5300 216960: the SU sounding selector','static int ath11k_mac_setup_bcn_tmpl(struct ath11k_vif *arvif)\n{')
body+=fn(stock,sounding).replace('ath11k_mac_set_he_txbf_conf','stock_conf')
body+=fn(mac,sounding)
gate=span(mac,'\tif (vif->type == NL80211_IFTYPE_AP) {\n\t\tif (!ret && old_state == IEEE80211_STA_AUTH &&','\t/* mac80211 may not be failed on the way down.')
body+='static void event(struct ath11k_vif *arvif, struct ieee80211_sta *sta, int old_state, int new_state, int ret)\n{\n\tstruct ieee80211_vif *vif = arvif->vif;\n'+gate+'}\n'
with tempfile.TemporaryDirectory() as tmp:
    d=Path(tmp)
    (d/'he-defs.inc').write_text(defs)
    (d/'he-paths.inc').write_text(body)
    shutil.copy2(here/'he.c',d/'he.c')
    cc,=tc.glob('*/bin/aarch64-openwrt-linux-musl-gcc')
    for compiler,flags,runner in [
            ('gcc',['-g','-O1','-no-pie','-fno-omit-frame-pointer','-fsanitize=address,undefined','-fno-sanitize-recover=all'],[]),
            (cc,['-O2','-static','-mcpu=cortex-a53'],['qemu-aarch64'])]:
        print('R7 tests',compiler, flush=True)
        subprocess.run([compiler,'-std=gnu11','-fno-strict-aliasing','-Wall','-Wextra','-Werror',*flags,'he.c','-o','he'],
                       env={**os.environ,'STAGING_DIR':str(tc)},cwd=d,check=True)
        subprocess.run([*runner,'./he'],cwd=d,check=True,timeout=120)
print('PASS pristine reversal, peer association, rate masks and WMM')
