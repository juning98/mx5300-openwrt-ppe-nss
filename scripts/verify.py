"""MX5300-only, read-only validator. Python 3.10+, no third-party imports."""
import argparse
import gzip
import hashlib
import io
import json
import pathlib
import struct
import subprocess
import tarfile
import zlib


def require(cond, what):
    if not cond:
        raise ValueError(what)


def fdt(data):
    magic, size, tree, strings = struct.unpack_from('>4I', data)
    require(magic == 0xd00dfeed and size <= len(data), 'FDT header')
    result, stack = {}, []
    while tree < size:
        token, = struct.unpack_from('>I', data, tree)
        tree += 4
        if token == 1:
            end = data.index(0, tree)
            stack.append(data[tree:end].decode())
            tree = (end + 4) & ~3
            result['/'.join(stack)] = {}
        elif token == 2:
            stack.pop()
        elif token == 3:
            n, name = struct.unpack_from('>II', data, tree)
            tree += 8
            name += strings
            key = data[name:data.index(0, name)].decode()
            result['/'.join(stack)][key] = data[tree:tree+n]
            tree = (tree+n+3) & ~3
        elif token == 9:
            require(not stack, 'incomplete DT')
            return result
        elif token != 4:
            raise ValueError('unknown FDT tag')
    raise ValueError('missing FDT end')


def check(fw, extract=None):
    b = fw.read_bytes()
    magic, crc, kind, size = struct.unpack('>4I', b[-16:])
    require(magic == 0x46577830 and kind == 0x01000000 and 24 < size < 8192, 'fwtool trailer')
    require(crc == zlib.crc32(b[:-16]) ^ 0xffffffff, 'firmware CRC32')
    meta = json.loads(b[-size+8:-16])
    v = meta['version']
    require(v['target'] == 'qualcommax/ipq807x' and v['board'] == 'linksys_mx5300', 'target')
    require(meta['supported_devices'] == ['linksys,mx5300'] and meta['compat_version'] == '1.0', 'compatibility')
    prefix = 'sysupgrade-linksys_mx5300/'
    with tarfile.open(fileobj=io.BytesIO(b[:-size]), mode='r:') as tar:
        require(sorted(tar.getnames()) == [prefix[:-1], prefix+'CONTROL', prefix+'kernel', prefix+'root'], 'tar layout')
        def part(k):
            m = tar.getmember(prefix+k)
            require(m.isfile(), 'unexpected symlink')
            return tar.extractfile(m).read()
        kernel, root = part('kernel'), part('root')
        require(part('CONTROL').strip() == b'BOARD=linksys_mx5300', 'CONTROL')
    require(0 < len(kernel) <= 6144*1024, '6 MiB FIT limit')
    require(len(b) <= 147456*1024 and len(root) <= 0x9000000, 'image/rootfs limit')
    require(root.startswith(b'hsqs') and struct.unpack_from('<H',root,28)[0]==4, 'SquashFS 4')
    fit = fdt(kernel)
    cfg = fit['/configurations']['default'].rstrip(b'\0').decode()
    blobs = {}
    for k in ['kernel','fdt']:
        node = '/images/' + fit['/configurations/'+cfg][k].rstrip(b'\0').decode()
        data = fit[node]['data']
        require(fit[node]['arch'] == b'arm64\0','FIT arch')
        for suffix, algo, digest in [('hash-1','crc32', struct.pack('>I',zlib.crc32(data))),
                                     ('hash-2','sha1',hashlib.sha1(data).digest())]:
            h = fit[node+'/'+suffix]
            require(h['algo'].rstrip(b'\0').decode()==algo and h['value']==digest, k+' '+algo)
        blobs[k]=data
    require(gzip.decompress(blobs['kernel'])[56:60] == b'ARM\x64','ARM64 Linux image')
    dt = fdt(blobs['fdt'])
    require(dt['']['compatible'].split(b'\0')[0] == b'linksys,mx5300','DT compatible')
    require(dt['']['model'] == b'Linksys MX5300\0', 'model')
    wanted = {'kernel':(0x1080000,0x9600000),'rootfs':(0x1680000,0x9000000),
              'alt_kernel':(0xa680000,0x9600000),'alt_rootfs':(0xac80000,0x9000000),
              '0:art':(0xf80000,0x80000),'u_env':(0x1000000,0x40000),
              's_env':(0x1040000,0x20000),'devinfo':(0x1060000,0x20000)}
    labels = {x['label'].rstrip(b'\0').decode():p for p,x in dt.items() if 'label' in x}
    for label, nums in wanted.items():
        require(dt[labels[label]]['reg']==struct.pack('>II',*nums),label+' reg')
    for port in ['lan1','lan2','lan3','lan4','wan']:
        require(port in labels,port)
    for offset, n, prop in [(0x1000,0x20000,'qcom,calibration-variant'),
                            (0x33000,0x2f20,'qcom,ath10k-calibration-variant')]:
        node, = [x for key,x in dt.items() if key.startswith(labels['0:art']+'/')
                 and x.get('reg')==struct.pack('>II',offset,n)]
        require(any(x.get(prop)==b'Linksys-MX5300\0' and x.get('nvmem-cells')==node['phandle']
                    for x in dt.values()), 'NVMEM calibration')
    for suffix in ['/nss@40000000','/wifi@c0000000','/wifi@0,0']:
        require(any(k.endswith(suffix) and x.get('status',b'okay\0')==b'okay\0' for k,x in dt.items()),suffix)
    require(any(b'ipq8074-ppe' in x.get('compatible',b'') and x.get('status',b'okay\0')==b'okay\0'
                for x in dt.values()),'PPE')
    if extract:
        extract.mkdir(parents=True,exist_ok=False)
        for k,data in [('kernel.fit',kernel),('board.dtb',blobs['fdt']),('root.squashfs',root)]:
            (extract/k).write_bytes(data)
        subprocess.run(['unsquashfs','-no-progress','-excludes','-d',extract/'root',
                        extract/'root.squashfs','dev/console'],
                       stdout=subprocess.DEVNULL,check=True)
    return dict(file=fw.name,sha256=hashlib.sha256(b).hexdigest(),size=len(b),fwtool=meta,
                kernel_size=len(kernel),kernel_limit=6291456,kernel_free=6291456-len(kernel),
                kernel_sha256=hashlib.sha256(kernel).hexdigest(),dtb_sha256=hashlib.sha256(blobs['fdt']).hexdigest(),
                root_size=len(root),root_partition=0x9000000,fit_hashes='kernel and fdt crc32 + sha1 OK',
                dtb='MX5300, dual slots, ART cells, PPE, NSS0, PCIe and AHB Wi-Fi OK')


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('firmware',type=pathlib.Path)
    p.add_argument('--extract',type=pathlib.Path)
    args=p.parse_args()
    print(json.dumps(check(args.firmware, args.extract),indent=2))
