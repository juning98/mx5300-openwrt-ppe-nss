"""Replace the verified NSS, ath11k and wifi-scripts packages, using the disposable ImageBuilder key."""
from pathlib import Path
import os, sys, subprocess, hashlib, shutil, re, tempfile

def ensure(ok, message):
    if not ok:
        raise SystemExit(message)

def sha(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()

def parse_scripts(dump):
    section = dump.split('\nscripts:\n', 1)[1].split('\n#', 1)[0]
    matches = re.findall(r'^  ([a-z-]+): \|\n((?:    [^\n]*(?:\n|$))+)',section,re.M)
    result = {name: ''.join(t[4:]+'\n' for t in lines.splitlines()) for name,lines in matches}
    ensure(sorted(result)==['post-install','post-upgrade','pre-deinstall'],'package script list')
    return result

def run(*args):
    return subprocess.check_output(args, text=True)

ib, drivers, out = (Path(x).resolve(strict=True) for x in sys.argv[1:])
ensure(ib==Path.cwd() and 'packages' in os.listdir() and ib.name=='ib','ImageBuilder workspace only')
tool=ib/'staging_dir/host/bin'
keys=ib/'keys'
apk=[tool/'apk','--keys-dir',keys,'--no-network']
origin=ib/'packages/kmod-nss-wifi-drv-7.3.8-r1.apk'
name='kmod-nss-wifi-drv'
version='7.3.8-r6'
bundle=ib/'packages'/(name+'-'+version+'.apk')
ensure(not bundle.exists() and sha(origin)=='f0838067425ce85ddff7c5ea5bb067bd3a5056bbc48313cf12897914265e5766','unexpected package input')
print(run(*apk,'verify',origin).strip())
raw=run(*apk,'adbdump',origin)
scripts=parse_scripts(raw)
src=Path('package/kernel/nss-wifi-drv/files')
ko=Path('lib/modules/7.3.8/nss-wifi-drv.ko')
files={'etc/init.d/nss-wifi':'nss-wifi.init',
       'etc/uci-defaults/90-nss-wifi-flowtable':'nss-wifi.uci-defaults',
       'usr/share/nss-wifi/flowtable.sh':'nss-wifi.flowtable',
       'etc/config/nss-wifi':'nss-wifi.config'}
with tempfile.TemporaryDirectory(dir=ib.parent) as tmp:
    base=Path(tmp)
    image=base/'payload'
    image.mkdir()
    run(*apk,'extract','--no-chown','--destination',image,origin)
    ensure((image/ko).read_bytes()==(drivers/'original'/ko.name).read_bytes(),'original module mismatch')
    ensure(all(not (drivers/k/'unresolved').stat().st_size for k in ('original','combined')),'unresolved symbols')
    for item,source in files.items():
        ensure((image/item).read_bytes()==(drivers/'original'/src/source).read_bytes(),item+' input')
        new=drivers/'combined'/src/source
        if item in ('etc/config/nss-wifi','usr/share/nss-wifi/flowtable.sh'):
            ensure((image/item).read_bytes()==new.read_bytes(),item+' changed')
        shutil.copyfile(new,image/item)
    shutil.copyfile(drivers/'combined'/ko.name,image/ko)
    ensure((image/ko).read_bytes()!= (drivers/'original'/ko.name).read_bytes(),'unpatched NSS driver')
    body=(image/ko).read_bytes()
    for marker in (b'mx_profile revision 216960', b'mx_status room', b'mx_soc generation',
                   b'reply_prio %u', b'mx_fail linear', b'mx_pool %u peak', b'p0_rule ip',b'p0_n2h seen'):
        ensure(marker in body,repr(marker))
    ensure(b'mx5300_trial' not in body and b'mx5300_match_radio' not in body,'trial module')
    info={'name':name,'version':version,'arch':'aarch64_cortex-a53','license':'GPL-2.0-only',
          'origin':'local/mx5300/nss-wifi-drv','tags':'openwrt:section=kernel',
          'description':'MX5300 216960 dual-radio resources, NSS 12.5 host fixes and directional bridge QoS',
          'depends':'kernel=7.3.8~b05d84a481f849a01d2ccf3d0fbe986a-r1 kmod-nft-bridge nss-firmware',
          'provides':'kmod-nss-wifi-drv-any'}
    cmd=[tool/'fakeroot',*apk,'mkpkg','--compression','none','--sign-key',keys/'local-private-key.pem','--files',image,'--output',bundle]
    for kind,data in scripts.items():
        path=base/kind
        path.write_text(data)
        cmd.extend(['--script',kind+':'+str(path)])
    for key,value in info.items():
        cmd.extend(['--info',key+':'+value])
    subprocess.run(cmd,check=True,env={**os.environ,'SOURCE_DATE_EPOCH':'0','STAGING_DIR_HOST':str(tool.parent)})
    print(run(*apk,'verify',bundle).strip())
    rebuilt=run(*apk,'adbdump',bundle)
    ensure(parse_scripts(rebuilt)==scripts,'preserved APK scripts')
    for val in info['depends'].split()+[info['provides']]:
        ensure('    - '+val+'\n' in rebuilt,val)
    ensure('user: builder' not in rebuilt and 'group: builder' not in rebuilt,'bad owner')
    def tree(root):
        return {p.relative_to(root).as_posix():(p.stat().st_mode & 0o777,sha(p))
                for p in root.rglob('*') if p.is_file()}
    verify=base/'check'
    verify.mkdir()
    run(*apk,'extract','--no-chown','--destination',verify,bundle)
    ensure(tree(image)==tree(verify) and len(tree(image))==8,'APK roundtrip')
    ensure(sha(image/Path('etc/config/nss-wifi')) in (image/'lib/apk/packages/kmod-nss-wifi-drv.conffiles_static').read_text(),
           'unchanged conffile hash')
    (out/'package.sha256').write_text(''.join(v[1]+'  '+k+'\n' for k,v in sorted(tree(image).items())))
    (out/'package.txt').write_text(rebuilt.split('\n# sig')[0].rstrip()+'\n')
    # The original stays in this temporary build tree outside the index.
    (ib/'packages'/origin.name).rename(ib.parent/origin.name)
    print('PASS new local',name,version,'with same abi, dependencies, hooks and config.')
    print(sha(image/ko),ko)

radio=drivers.parent/'radio'
name='kmod-ath11k'
version='7.3.8.7.2-r25'
origin=ib/'packages/kmod-ath11k-7.3.8.7.2-r20.apk'
bundle=ib/'packages'/(name+'-'+version+'.apk')
ensure(not bundle.exists() and sha(origin)=='c6a41999de3ae6c0c6b725928de8d7096e17ef15ef59b07b5f6120d7ea3b1fe4','unexpected WLAN APK')
print(run(*apk,'verify',origin).strip())
raw=run(*apk,'adbdump',origin)
scripts=parse_scripts(raw)
ko=Path('lib/modules/7.3.8/ath11k.ko')
with tempfile.TemporaryDirectory(dir=ib.parent) as tmp:
    base=Path(tmp)
    image=base/'payload'
    image.mkdir()
    run(*apk,'extract','--no-chown','--destination',image,origin)
    before=tree(image)
    ensure(set(before)=={ko.as_posix(),'lib/apk/packages/kmod-ath11k.list'},'unexpected ath11k files')
    ensure((image/ko).read_bytes()==(radio/'original'/ko.name).read_bytes(),'ath11k byte mismatch')
    ensure(all(not (radio/k/'unresolved').stat().st_size for k in ('original','combined')),'missing WLAN symbols')
    shutil.copyfile(radio/'combined'/ko.name,image/ko)
    body=(image/ko).read_bytes()
    ensure(b'mx5300_oem_he' in body and b'mx5300_oem_ap' in body and
           b'mx5300_r3 eligible_5g' in body and b'mx_htt messages' not in body,'check AP profile and diagnostic removal')
    info={'name':name,'version':version,'arch':'aarch64_cortex-a53','license':'GPL-2.0-only',
          'origin':'local/mx5300/mac80211','tags':'openwrt:section=kernel',
          'description':'Qualcomm ath11k with MX5300 216960 NSS AP TX aggregation, PDEV and TQM diagnostics',
          'url':'https://wireless.wiki.kernel.org/en/users/drivers/ath11k',
          'depends':'kernel=7.3.8~b05d84a481f849a01d2ccf3d0fbe986a-r1 kmod-ath kmod-hwmon-core kmod-nss-wifi-drv kmod-qcom-qmi-helpers kmod-thermal',
          'provides':'kmod-ath11k-any'}
    cmd=[tool/'fakeroot',*apk,'mkpkg','--compression','none','--sign-key',keys/'local-private-key.pem','--files',image,'--output',bundle]
    for kind,data in scripts.items():
        path=base/kind
        path.write_text(data)
        cmd.extend(['--script',kind+':'+str(path)])
    for key,value in info.items():
        cmd.extend(['--info',key+':'+value])
    subprocess.run(cmd,check=True,env={**os.environ,'SOURCE_DATE_EPOCH':'0','STAGING_DIR_HOST':str(tool.parent)})
    print(run(*apk,'verify',bundle).strip())
    rebuilt=run(*apk,'adbdump',bundle)
    ensure(parse_scripts(rebuilt)==scripts,'WLAN package hooks')
    def deps(dump):
        return re.findall(r'^    - (.*)$',dump.split('paths:',1)[0],re.M)
    ensure(deps(raw)==deps(rebuilt),'WLAN package dependencies / provides / tags')
    verify=base/'check'
    verify.mkdir()
    run(*apk,'extract','--no-chown','--destination',verify,bundle)
    after=tree(verify)
    ensure(after==tree(image) and {x for x in after if after[x]!=before[x]}=={ko.as_posix()},'ath11k roundtrip')
    ensure('user: builder' not in rebuilt and 'group: builder' not in rebuilt,'bad WLAN owner')
    with (out/'package.sha256').open('a') as outfp:
        outfp.write(''.join(v[1]+'  '+k+'\n' for k,v in sorted(after.items())))
    (out/'package-ath11k.txt').write_text(rebuilt.split('\n# sig')[0].rstrip()+'\n')
    origin.rename(ib.parent/origin.name)
    print('PASS new local',name,version,'same dependencies, hooks, and file list')
    print(sha(image/ko),ko)

name='wifi-scripts'
version='1.0-r7'
origin=ib/'packages/wifi-scripts-1.0-r6.apk'
bundle=ib/'packages'/(name+'-'+version+'.apk')
ensure(not bundle.exists() and sha(origin)=='0786ec5891e2f78a51bcc0401ddc36e7718f2297f184629cc9e628364d35fa0e','unexpected wifi-scripts APK')
print(run(*apk,'verify',origin).strip())
raw=run(*apk,'adbdump',origin)
scripts=parse_scripts(raw)
uc=Path('usr/share/ucode/wifi/hostapd.uc')
with tempfile.TemporaryDirectory(dir=ib.parent) as tmp:
    base=Path(tmp)
    image=base/'payload'
    image.mkdir()
    run(*apk,'extract','--no-chown','--destination',image,origin)
    before=tree(image)
    ensure(len(before)==33 and not any(p.is_symlink() for p in image.rglob('*')),'unexpected wifi-scripts files')
    ensure(sha(image/uc)=='6ba4d995f0ab29c90b9aa5a18b8dad1c69436153ba9ecb72d2979575ab318883','unexpected hostapd.uc')
    patch=Path(__file__).resolve().parent/'patches/220-mx5300-ap-be.patch'
    subprocess.run(['patch','--batch','--fuzz=0','-d',image,'-p1','-i',patch],check=True)
    ensure(sha(image/uc)=='f687e19c15c28da10cd60ae881b3e465a6e8c0e71a3638c04b485d274c29a039','incorrect AP default')
    info={'name':name,'version':version,'arch':'noarch','license':'GPL-2.0',
          'origin':'local/mx5300/wifi-scripts','tags':'openwrt:section=utils',
          'description':'Wi-Fi setup with MX5300 216960 integrated 5 GHz AP BE defaults',
          'depends':'libc netifd ucode ucode-mod-digest ucode-mod-nl80211 ucode-mod-rtnl ucode-mod-ubus ucode-mod-uci',
          'provides':'wifi-scripts-any'}
    cmd=[tool/'fakeroot',*apk,'mkpkg','--compression','none','--sign-key',keys/'local-private-key.pem','--files',image,'--output',bundle]
    for kind,data in scripts.items():
        path=base/kind
        path.write_text(data)
        cmd.extend(['--script',kind+':'+str(path)])
    for key,value in info.items():
        cmd.extend(['--info',key+':'+value])
    subprocess.run(cmd,check=True,env={**os.environ,'SOURCE_DATE_EPOCH':'0','STAGING_DIR_HOST':str(tool.parent)})
    print(run(*apk,'verify',bundle).strip())
    rebuilt=run(*apk,'adbdump',bundle)
    ensure(parse_scripts(rebuilt)==scripts,'wifi-scripts package hooks')
    def deps(dump):
        return re.findall(r'^    - (.*)$',dump.split('paths:',1)[0],re.M)
    ensure(deps(raw)==deps(rebuilt),'wifi-scripts package dependencies / provides / tags')
    verify=base/'check'
    verify.mkdir()
    run(*apk,'extract','--no-chown','--destination',verify,bundle)
    after=tree(verify)
    ensure(after==tree(image) and set(after)==set(before) and
           {x for x in after if after[x]!=before[x]}=={uc.as_posix()},'wifi-scripts roundtrip')
    ensure('user: builder' not in rebuilt and 'group: builder' not in rebuilt,'bad wifi-scripts owner')
    with (out/'package.sha256').open('a') as outfp:
        outfp.write(''.join(v[1]+'  '+k+'\n' for k,v in sorted(after.items())))
    (out/'package-wifi-scripts.txt').write_text(rebuilt.split('\n# sig')[0].rstrip()+'\n')
    origin.rename(ib.parent/origin.name)
    print('PASS new local',name,version,'same dependencies, hooks, and file list')
    print(sha(image/uc),uc)
