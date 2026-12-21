#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Prepare a fresh OpenWrt source tree for one MX5300. No device access."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PORT = ROOT / 'port/mx5300'
LOCK = json.loads((ROOT / 'config/source.json').read_text())
ENV = dict(os.environ, LC_ALL='C', TZ='UTC', GIT_TERMINAL_PROMPT='0')


def run(where, *args, capture=False):
    return subprocess.run(args, cwd=where, env=ENV, check=True, text=True,
                          stdout=subprocess.PIPE if capture else None).stdout


def checkout(where, name, mirror):
    repo, commit = LOCK[name]
    uri = ((mirror / name).resolve(strict=True).as_uri() if mirror
           else 'https://github.com/' + repo + '.git')
    where.mkdir()
    run(where, 'git', 'init', '-q')
    run(where, 'git', 'remote', 'add', 'origin', uri)
    run(where, 'git', '-c', 'http.version=HTTP/1.1', 'fetch', '-q', '--depth=1',
        '--no-tags', 'origin', commit)
    run(where, 'git', 'checkout', '--detach', '-q', commit)
    if run(where, 'git', 'rev-parse', 'HEAD', capture=True).strip() != commit:
        sys.exit(f'Unexpected commit for {name}')
    print(name, commit, flush=True)


def substitute(file, pairs):
    text = file.read_text()
    for before, after in pairs:
        if text.count(before) != 1:
            sys.exit(f'Unexpected input in {file}: {before}')
        text = text.replace(before, after)
    file.write_text(text)


def apply(where, name):
    out = run(where, 'patch', '-p1', '--batch', '--forward', '--fuzz=0',
              '-i', PORT / 'patches' / name, capture=True)
    if re.search(r'offset|fuzz|FAILED', out, re.I):
        sys.exit(out)
    print('Applied', name)


def install_board(ow):
    apply(ow, '100-mx5300-nss.patch')
    substitute(ow / 'package/kernel/nss-wifi-drv/Makefile',
               [('PKG_RELEASE:=1\n', 'PKG_RELEASE:=6\n')])
    # The NSS patches run after the generic ath11k series in this tree.
    wlan = ow / 'package/kernel/mac80211'
    series = wlan / 'patches/nss-wifi'
    if sorted(series.glob('*.patch'))[-1].name[:3] != '919':
        sys.exit('Unexpected ath11k patch order')
    shutil.copyfile(PORT / 'patches/210-mx5300-ath11k.patch', series / '990-mx5300.patch')
    substitute(wlan / 'Makefile', [('PKG_RELEASE:=20\n', 'PKG_RELEASE:=25\n')])
    wifi = ow / 'package/network/config/wifi-scripts'
    apply(wifi / 'files-ucode', '220-mx5300-ap-be.patch')
    substitute(wifi / 'Makefile', [('PKG_RELEASE:=6\n', 'PKG_RELEASE:=7\n')])
    # Pin the SQM implementation supplied by this OpenWrt tree.
    sqm = (ow / 'package/network/utils/sqm-scripts/Makefile').read_text()
    if '5e594b9d10ee88de8153337acc5d6973b22db849' not in sqm:
        sys.exit('Unexpected SQM source')
    pkg = ow / 'package/mx5300-status'
    pkg.mkdir()
    shutil.copyfile(PORT / 'status.mk', pkg / 'Makefile')
    shutil.copytree(ROOT / 'src', pkg / 'src')
    shutil.copytree(ROOT / 'files', pkg / 'files')
    for item in (pkg / 'files').rglob('*'):
        if item.is_file():
            item.chmod(0o755 if item.parent.name in ('uci-defaults', 'preinit') else 0o644)
    marker = pkg / 'files/usr/share/mx5300/build'
    marker.write_text(marker.read_text().replace('216960-R7\n', '216960-R7-source\n'))


def configure(ow):
    conf = {}
    for seed in [ow / 'seeds/qualcommax-nss-wifi.seed', ROOT / 'config/mx5300.seed']:
        for line in seed.read_text().splitlines():
            key = re.fullmatch(r'(?:# )?(CONFIG_[^= ]+)(?:=.*| is not set)', line)
            if key:
                conf[key[1]] = line
    for token in (ROOT / 'config/packages.txt').read_text().split():
        key = 'CONFIG_PACKAGE_' + token.lstrip('-')
        conf[key] = f'# {key} is not set' if token.startswith('-') else key + '=y'
    (ow / '.config').write_text('\n'.join(conf.values()) + '\n')
    run(ow, 'make', 'defconfig')
    enabled = set((ow / '.config').read_text().splitlines())
    missing = [item for item in conf.values() if item.endswith('=y') and item not in enabled]
    if missing:
        sys.exit('Unresolved selections: ' + ', '.join(missing))
    if 'CONFIG_KERNEL_RUST=y' in enabled or 'CONFIG_KERNEL_CC_STACKPROTECTOR_STRONG=y' in enabled:
        sys.exit('Check kernel space on the 6 MiB partition')
    print('Prepared', ow)
    print('Next: make -C', ow, '-j4 download && make -C', ow, '-j4')


def main():
    arg = argparse.ArgumentParser(description=__doc__)
    arg.add_argument('directory', type=Path, help='new build directory, no spaces')
    arg.add_argument('--mirror', type=Path, help='local Git repositories named as in config/source.json')
    opts = arg.parse_args()
    dest = opts.directory.resolve()
    if os.geteuid() == 0 or re.search(r'\s', str(dest)):
        sys.exit('Use an unprivileged account and a path without whitespace')
    dest.mkdir(parents=True, exist_ok=False)
    for name in LOCK:
        checkout(dest / name, name, opts.mirror)
    ow = dest / 'openwrt'
    install_board(ow)
    (ow / 'feeds.conf').write_text(''.join(
        f'src-link {name} {dest / name}\n' for name in LOCK if name != 'openwrt'))
    run(ow, './scripts/feeds', 'update', '-a')
    run(ow, './scripts/feeds', 'install', '-a')
    configure(ow)


if __name__ == '__main__':
    main()
