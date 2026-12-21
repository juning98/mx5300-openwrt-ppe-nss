#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Regenerate the public upstream source archive used by the offline recipe."""
import argparse
from pathlib import Path
import subprocess
import tempfile
from inputs import ROOT, digest
from source import LOCK, checkout

EXPECTED = 'a60ef26163d6092293eac96ad732576d0238645f2d827e96a61db4b2d9120ada'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--mirror', type=Path)
    args = parser.parse_args()
    out = ROOT / 'config/upstream/openwrt-ppe-nss-618dace8.tar.gz'
    out.parent.mkdir(parents=True, exist_ok=True)
    if not out.exists():
        with tempfile.TemporaryDirectory(dir=out.parent) as tmp:
            dst = Path(tmp) / 'openwrt'
            checkout(dst, 'openwrt', args.mirror)
            archive = Path(tmp) / out.name
            subprocess.run(['git', 'archive', '--format=tar.gz', '--prefix=openwrt-ppe-nss/',
                            '-o', archive, LOCK['openwrt'][1]], cwd=dst, check=True)
            if digest(archive) != EXPECTED:
                raise SystemExit('Unexpected archive digest. Check Git and gzip versions.')
            archive.rename(out)
    if digest(out) != EXPECTED:
        raise SystemExit('Existing archive does not match the source lock')
    print('PASS', EXPECTED, out.name)


if __name__ == '__main__':
    main()
