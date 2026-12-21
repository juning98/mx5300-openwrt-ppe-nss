"""Run the built NSS and TCL code on ASan/UBSan and ARM64."""
from pathlib import Path
import os
import re
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent


def snippet(t, start, end, retain=False):
    pos = t.index(start)
    stop = t.index(end, pos) + (len(end) if retain else 0)
    return t[pos:stop] + '\n'


def definition(t, key):
    return snippet(t, key, '\n};', True)


def function(t, key):
    return snippet(t, key, '\n}', True)


def make_headers(root):
    h, r = [(root/n).read_text() for n in ('nss_drv.h', 'nss_ring.c')]
    names = r'NSS_(?:H2N_(?:RINGS|RING_DATA|FLAG_\w+|BUFFER_PACKET|INTR_DATA_CMD)|N2H_(?:RINGS|BUFFER_\w+)|INTERFACE_MAX|RING_ENTRIES)'
    decl = '\n'.join(line for line in h.splitlines() if re.match(r'^#define '+names+r'\s+', line))+'\n'
    for key in ['h2n_descriptor','n2h_descriptor','nss_h2n_ring','nss_n2h_ring']:
        decl += definition(h, 'struct '+key+' {')
    funcs = snippet(r, '#define NSS_MX_N2H_L4_VALID', '/* Hand up a frame')
    funcs += function(r, 'static bool nss_data_recv(')
    funcs += function(r, 'int nss_data_send(')
    return decl, funcs


def map_code(root):
    h, r, m = [(root/n).read_text() for n in ('hal.h','hal_tx.c','mac.c')]
    keys = r'HAL_(?:DSCP_TID_\w+|TCL1_RING_(?:CMN_CTRL_REG|CMN_CTRL_DSCP_TID_MAP_PROG_EN|FIELD_DSCP_TID_MAP[0-7]|DSCP_TID_MAP))'
    data = '\n'.join(x for x in h.splitlines() if re.match(r'#define '+keys+r'\s+', x))+'\n'
    data += snippet(r,'#define DSCP_TID_MAP_TBL_ENTRY_SIZE','void ath11k_hal_tx_cmd_desc_setup(')
    data += snippet(m,'static bool ath11k_mx5300_board(', 'static bool ath11k_mx5300_ap(')
    data += function(r,'void ath11k_hal_tx_set_dscp_tid_map(')
    return data


def main(work):
    if not __debug__:
        raise SystemExit('Assertions required')
    from layout import layout
    new, ath, tc = layout(work)
    cc, = tc.glob('*/bin/aarch64-openwrt-linux-musl-gcc')
    with tempfile.TemporaryDirectory() as temp:
        d=Path(temp)
        for label, compiler, options, emulator in [
            ('asan','gcc',['-O1','-g','-no-pie','-fsanitize=address,undefined','-fno-sanitize-recover=all'],[]),
            ('arm64',cc,['-O2','-static','-mcpu=cortex-a53'],['qemu-aarch64'])]:
            def build(test,*opts):
                subprocess.run([compiler,'-std=gnu11','-Wall','-Wextra','-Werror','-Wno-unused-parameter',
                                '-fno-strict-aliasing',*options,*opts,'-I',d,HERE/test,'-o','verify'],cwd=d,check=True,
                               env={**os.environ,'STAGING_DIR':str(tc)})
                result=subprocess.run([*emulator,'./verify'],cwd=d,check=True,timeout=90,stdout=subprocess.PIPE)
                print(label,result.stdout.decode().strip(),flush=True)
            decl,funcs=make_headers(new)
            (d/'decl.inc').write_text(decl)
            (d/'actual.inc').write_text(funcs)
            build('priority.c')
            (d/'map.inc').write_text(map_code(ath))
            build('tcl.c')
        print('PASS R7 production datapath and TCL map on both architectures',flush=True)


if __name__=='__main__':
    main(Path(sys.argv[1]).resolve(strict=True))
