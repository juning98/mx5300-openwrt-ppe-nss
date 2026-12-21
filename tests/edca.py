"""Compare the real ARM64 ucode generator with a copy with the BE patch reversed. Disposable VM only."""
from pathlib import Path
import json,sys,tempfile,subprocess,shutil,hashlib,re,os
ROOT=Path(__file__).resolve().parents[1]

assert __debug__
root=Path(sys.argv[1]).resolve(strict=True)
assert os.geteuid()!=0 and (root/'usr/share/mx5300/build').is_file()
cases=[
    ('phy1','5g','HE80',{}),
    ('phy3','5g','HE160',{}),
    ('phy1','5g','VHT80',{}),
    ('phy1','5g','HE20',{}),
    ('phy1','5g','HE40',{}),
    ('phy1','5g','HE80',{'tx_queue_data2_burst':'2.0'}),
    ('phy1','5g','HE80',{'tx_queue_data2_burst':0}),
    ('phy1','5g','HE80',{'tx_burst':'1.5'}),
    ('phy1','5g','HE80',{'tx_burst':0}),
    ('phy1','5g','HE80',{'hostapd_options':['tx_queue_data2_burst=1.2']}),
    ('phy0','5g','VHT80',{}),          # unrelated PCI radio
    ('phy2','5g','HE80',{}),           # ineligible marker
    ('phy4','5g','HE80',{}),           # truncated marker
    ('phy5','5g','HE80',{}),           # different marker
    ('phy1','2g','HE20',{}),
    ('phy1','6g','HE80',{}),
    ('phy1','5g','HT20',{}),
    ('phy99','5g','HE80',{}),
    ('../phy1','5g','HE80',{}),
    ('phy1','5g','HE80',{'tx_burst':'2.3'}),
]
def run(src):
    with tempfile.TemporaryDirectory() as tmp:
        dst=Path(tmp)
        shutil.copytree(src,dst,dirs_exist_ok=True,symlinks=True)
        assert not (dst/'dev/mtd0').exists() and not (dst/'proc/1').exists()
        def put(path,text):
            p=dst/path
            assert p.resolve().is_relative_to(dst)
            p.parent.mkdir(parents=True,exist_ok=True)
            p.write_text(text)
        p='usr/share/ucode/wifi/'
        common=(dst/(p+'common.uc')).read_text()
        query=common[common.index('export function wiphy_info('):common.index('export function wiphy_band(')]
        put(p+'common.uc',common.replace(query,"""export function wiphy_info(phy) {
    let band = { ht_capa: 65535, vht_capa: 0, iftype_data: [
        { iftypes:{ap:true}, he_cap_mac:[0,0,0,0], he_cap_phy:[0,0,0,0,0,0,0,0], eht_cap_phy:[] }
    ] };
    return { extended_features:[], wiphy_bands: [band,band,band,band] };
};
"""))
        # Append a fixture export. generate(), validate() and the actual AP
        # code including the pathname, file read, lookup and emission are intact.
        body=(dst/(p+'hostapd.uc')).read_text()
        put(p+'hostapd.uc',body+"""
export function mx_generate(phy, config) {
    validate('device', config);
    config.phy = phy;
    flush_config();
    generate(config);
    return dump_config();
};
""")
        put('dev/null','')
        put('tmp/run.uc',"""import { mx_generate } from 'wifi.hostapd';
import * as fs from 'fs';
global.ubus = { call: (obj,method) => ({}) };
let result = [];
for (let item in json(fs.readfile('/tmp/cases.json')))
    push(result, mx_generate(item[0],item[1]));
fs.writefile('/tmp/result.json',sprintf('%J', result));
""")
        put('tmp/cases.json',json.dumps([[phy,{'band':band,'htmode':ht,'channel':36 if band=='5g' else 1,**opts}]
                                        for phy,band,ht,opts in cases]))
        for idx,signal in [(1,'1\nmx_wmm pdev 1\n'),(2,'0\n'),(3,'1\n'),(4,'1'),(5,'10\n')]:
            put(f'sys/kernel/debug/ieee80211/phy{idx}/ath11k/mx5300_tqm','mx5300_r3 eligible_5g '+signal)
        subprocess.run(['sudo','-n','chroot',dst,'/usr/bin/ucode','/tmp/run.uc'],check=True,timeout=30)
        return json.loads((dst/'tmp/result.json').read_text())
with tempfile.TemporaryDirectory() as td:
    src=Path(td)/'stock'
    shutil.copytree(root,src,symlinks=True)
    subprocess.run(['patch','--batch','-R','--fuzz=0','-p1','-d',src,'-i',ROOT/'port/mx5300/patches/220-mx5300-ap-be.patch'],check=True)
    before=run(src)
after=run(root)
assert len(before)==len(after)==len(cases)
for i,(a,b) in enumerate(zip(before,after)):
    aa,bb=[re.findall(r'^tx_queue_data2_burst=(.*)$',t,re.M) for t in (a,b)]
    print(i,cases[i],aa,bb)
    if i in (0,1,2,3,4,9):
        assert aa[0]=='2.0' and bb[0]=='0.0'
        assert a.replace('tx_queue_data2_burst=2.0\n','tx_queue_data2_burst=0.0\n',1)==b
        if i==9:assert aa[-1]==bb[-1]=='1.2'
    else:
        assert a==b,i
        if i in (5,6,7,8,19):
            assert len(bb)==1 and float(bb[0])=={5:2,6:0,7:1.5,8:0,19:2.3}[i]
        if i in (10,11,12,13,17,18):assert bb==['2.0']
print('PASS',len(cases),'upstream/R7 ARM64 generator pairs including aliases, explicit zero, raw options, missing and malformed markers')
