#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Recompute the public figures, with no private logs or external libraries."""
import csv
from decimal import Decimal as D
from pathlib import Path
import re
from statistics import median

DATA = Path(__file__).resolve().parents[1] / 'docs/data/wifi.csv'
COLUMNS = ('run phase seconds streams target up down total share p95 timeout_ms missing reportHz '
           'drop0 drop1 drop3 msdu_total segments_resent desc_fail enq_fail hw_full error4 '
           'ppe_hardware_op_failed').split()
ORDER = ('upload', 'download', 'bidir', 'single_rx', 'single_duplex', 'four_unpaced',
         'four_100', 'four_75', 'free_pre', 'at_440', 'at_450', 'at_460', 'free_post')


def check_data():
    if not __debug__:
        raise SystemExit('Run with assertions enabled')
    with DATA.open(encoding='utf-8', newline='') as f:
        reader = csv.DictReader(f)
        assert reader.fieldnames == COLUMNS
        rows = list(reader)
    assert len(rows) == 48 and len({(r['run'], r['phase']) for r in rows}) == len(rows)
    for r in rows:
        assert set(r) == set(COLUMNS)
        assert re.fullmatch(r'R[56]-(?:[123]|forward|reverse|matched)', r['run'])
        assert r['phase'] in ORDER
        for key in COLUMNS[2:]:
            assert re.fullmatch(r'[0-9]+(?:\.[0-9]+)?', r[key]) or (key in ('up', 'down', 'target', 'share') and not r[key])
            r[key] = D(r[key]) if r[key] else None
        assert abs((r['up'] or 0) + (r['down'] or 0) - r['total']) < D('0.0001')
        if r['share'] is not None:
            assert abs(100 * r['down'] / r['total'] - r['share']) < D('0.0001')
        assert all(r[k] == 0 for k in ('desc_fail', 'enq_fail', 'hw_full', 'error4', 'ppe_hardware_op_failed'))
    return rows


def show(version, rows):
    phases = [r for r in rows if r['run'].startswith(version + '-')]
    assert len(phases) == 24 and sum(r['seconds'] for r in phases) == 735
    print(version, 'phase            n    total    down%  p95_ms  VDEV_Hz   drop0   TCP_Retx  missed')
    for phase in ORDER:
        part = [r for r in phases if r['phase'] == phase]
        if phase in ORDER[:3]:
            assert len(part) == 3 and all(r['streams'] == 4 for r in part)
        def med(k):
            return f'{median(r[k] for r in part):.2f}' if part[0][k] is not None else '-'
        def total(k):
            return int(sum(r[k] for r in part))
        print(f'   {phase:16s} {len(part):2d} {med("total"):>8s} {med("share"):>8s} '
              f'{med("p95"):>7s} {med("reportHz"):>8s} {total("drop0"):7d} '
              f'{total("segments_resent"):10d} {total("missing"):7d}')
        if phase == 'bidir':
            ppm = D(1000000) * total('drop0') / total('msdu_total')
            print(f'   drop0 per million reported MSDUs = {ppm:.1f}')


if __name__ == '__main__':
    values = check_data()
    for ver in ('R5', 'R6'):
        show(ver, values)
    print('PASS 48 stages, 735 seconds per revision. Dashes indicate unavailable or inapplicable values.')
