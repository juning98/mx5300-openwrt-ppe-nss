"""Check the extracted SquashFS, including overlay byte identity and ABI."""
from pathlib import Path
import sys
import hashlib
import json
import subprocess

root, out, files = map(Path,sys.argv[1:])
def check(b,k):
    if not b: raise ValueError(str(k))

profile = json.loads((out/'profiles.json').read_bytes())
check(profile['linux_kernel']['version']=='7.3.8','kernel version')
p=profile['profiles']['linksys_mx5300']
sysimg, = [i for i in p['images'] if i['type']=='sysupgrade']
fw=(out/sysimg['name']).read_bytes()
check(sysimg['sha256']==hashlib.sha256(fw).hexdigest() and sysimg['size']==len(fw),'profile digest')
manifest={n:v for n,v in (l.split(' - ',1) for l in next(out.glob('*.manifest')).read_text().splitlines())}
check(profile['linux_kernel']['vermagic'] in manifest['kernel'],'kernel ABI')
for n in """luci luci-app-firewall luci-app-package-manager luci-i18n-base-zh-cn
    luci-proto-wireguard wireguard-tools kmod-wireguard kmod-usb3 kmod-usb-dwc3-qcom
    kmod-usb-storage-uas block-mount kmod-fs-vfat kmod-fs-ext4 kmod-fs-exfat kmod-fs-ntfs3
    htop tcpdump ethtool-full iperf3 conntrack ip-bridge odhcp6c odhcpd-ipv6only
    firewall4 apk-openssl dropbear openssh-sftp-server wpad-openssl
    kmod-nft-offload kmod-nf-conntrack-netlink kmod-nss-wifi-drv nss-firmware-ipq807x
    kmod-ath10k-ct ath10k-firmware-qca9984-ct kmod-ath11k-ahb ath11k-firmware-ipq8074
    ipq-wifi-linksys_mx5300 qca-ppe-qos luci-app-qca-ppe-qos luci-app-sqm sqm-scripts
    devlink dcb tc-tiny kmod-sched-mqprio kmod-sched-flower kmod-sched-act-pedit
    uboot-envtools ppe-help""".split():
    check(n in manifest,n)
for k in ['etc/rc.d/S19nss-wifi','etc/rc.d/S99bootcount','etc/rc.d/S93smp_affinity',
          'usr/lib/sqm/hw_ppe.qos','lib/modules/7.3.8/nss-wifi-drv.ko',
          'lib/modules/7.3.8/ath10k_pci.ko','lib/modules/7.3.8/ath11k_ahb.ko',
          'lib/firmware/qca-nss0-retail-12.5.bin','lib/firmware/IPQ8074/q6_fw.mdt',
          'lib/firmware/ath10k/QCA9984/hw1.0/firmware-5.bin','etc/apk/keys/public-key.pem',
          'etc/apk/keys/openwrt-snapshots.pem','usr/share/zoneinfo/Asia/Shanghai']:
    check((root/k).is_file(),k)
for name in ['ath10k/QCA9984/hw1.0','ath11k/IPQ8074/hw2.0']:
    check(b'Linksys-MX5300' in (root/'lib/firmware'/name/'board-2.bin').read_bytes(),name)
for f in files.rglob('*'):
    if not f.is_file(): continue
    target=root/f.relative_to(files)
    check(f.read_bytes()==target.read_bytes(),target)
    if f.suffix=='.json': json.loads(target.read_bytes())
    if f.stat().st_mode & 0o111: check(target.stat().st_mode & 0o111,target)
plugin=root/'usr/libexec/rpcd/mx5300'
check(json.loads(subprocess.check_output(['qemu-aarch64',plugin,'list']))=={'status':{},'table':{}},'rpcd')
print(f"SquashFS verified: {len(manifest)} packages, radio calibration variants and overlay OK")
