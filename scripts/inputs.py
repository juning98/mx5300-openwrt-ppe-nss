#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Offline check of the original ImageBuilder inputs. Never download floating feeds."""
import hashlib
import json
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]


def digest(file):
    h = hashlib.sha256()
    with file.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
    return h.hexdigest()


def verify(cache):
    lock = json.loads((ROOT / 'config/inputs.json').read_text())
    problems = []
    for name, ref in lock.items():
        path = cache / name
        if not path.is_file():
            problems.append('Missing ' + name)
        elif digest(path) != ref['sha256']:
            problems.append('SHA256 mismatch ' + name)
    if {x.name for x in (cache / 'extra').glob('*.apk')} != {
            pathlib.Path(k).name for k in lock if k.startswith('extra/')}:
        problems.append('Unexpected supplemental APK set')
    if problems:
        sys.exit('\n'.join(problems) + '\nFor a fresh build, use scripts/source.py. See BUILD.md.')
    print(f'{len(lock)} offline inputs verified')


if __name__ == '__main__':
    verify(pathlib.Path(sys.argv[1]).resolve())
