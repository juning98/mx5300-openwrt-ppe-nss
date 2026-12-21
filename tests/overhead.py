#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Replay counts of R6 diagnostic work. No clocks, instruction counts or simulated speedups."""
import csv
from decimal import Decimal as D
from pathlib import Path
import re

DATA = Path(__file__).resolve().parents[1] / 'docs/data'
RUNS = ('R6-1', 'R6-2', 'R6-3', 'R6-forward', 'R6-reverse', 'R6-matched')
PHASES = ('pre', 'upload', 'download', 'bidir')
SHARED = 'soc_valid peer_entries ap5_ppdu ap2_ppdu rx_packet tx_posted'.split()


def read(name, fields):
    with (DATA / name).open(encoding='ascii', newline='') as f:
        reader = csv.DictReader(f)
        assert reader.fieldnames == fields.split()
        rows = list(reader)
    for row in rows:
        assert set(row) == set(reader.fieldnames) and row['run'] in RUNS
        for k, v in row.items():
            if k in ('run', 'phase'):
                continue
            if k == 'seconds':
                assert re.fullmatch(r'[1-9]\d*\.\d{2}', v)
                row[k] = D(v)
            else:
                assert re.fullmatch(r'\d+', v)
                row[k] = int(v)
    return rows


def checked_data():
    if not __debug__:
        raise SystemExit('Do not disable assertions')
    sessions = read('r6-work.csv',
                    'run seconds soc_valid peer_reports peer_entries ap5_ppdu ap2_ppdu '
                    'rx_packet rx_status rx_returned rx_response rx_bad tx_posted tx_busy '
                    'vdev_reports census_calls slots_visited soc_copy_bytes')
    census = read('r6-census.csv', 'run slot events')
    phases = read('r6-phases.csv',
                  'run phase windows seconds census_calls slots_visited ' + ' '.join(SHARED))
    assert tuple(r['run'] for r in sessions) == RUNS
    assert len(census) == 6 * 21 and len(phases) == 30
    with (DATA / 'wifi.csv').open(encoding='ascii', newline='') as f:
        expected = {(r['run'], r['phase']) for r in csv.DictReader(f) if r['run'] in RUNS}
    assert {(r['run'], r['phase']) for r in phases} == expected | {(run, 'pre') for run in RUNS}
    for row in sessions:
        slots = [s for s in census if s['run'] == row['run']]
        assert [s['slot'] for s in slots] == list(range(1, 22))
        assert sum(s['events'] for s in slots) == row['census_calls']
        assert sum(s['slot'] * s['events'] for s in slots) == row['slots_visited']
        assert row['soc_copy_bytes'] == 4 * 256 * row['soc_valid']
        assert row['rx_bad'] == row['tx_busy'] == 0
        subset = [p for p in phases if p['run'] == row['run']]
        for key in ['seconds', 'census_calls', 'slots_visited'] + SHARED:
            assert sum(p[key] for p in subset) <= row[key]
        assert sum(p['windows'] for p in subset) < 100
    assert sum(s['seconds'] for s in sessions) == D('1293.72')
    assert sum(s['ap5_ppdu'] for s in sessions) == 447226
    assert sum(s['vdev_reports'] for s in sessions) == 38922
    return sessions, phases


def main():
    sessions, phases = checked_data()
    for field in ['census_calls', 'slots_visited', 'soc_valid', 'soc_copy_bytes', 'peer_entries',
                  'ap5_ppdu', 'ap2_ppdu', 'rx_status', 'rx_packet', 'tx_posted']:
        print(f'{field:20} {sum(s[field] for s in sessions):>12,}')
    print('Phase       windows  seconds   calls/s   slots/s   SoC/s   5 GHz PPDU/s')
    for phase in PHASES:
        rows = [p for p in phases if p['run'] in RUNS[:3] and p['phase'] == phase]
        assert len(rows) == 3
        duration = sum(p['seconds'] for p in rows)
        def rate(key):
            return sum(p[key] for p in rows) / duration
        print(f'{phase:11} {sum(p["windows"] for p in rows):>7} {duration:>8} '
              f'{rate("census_calls"):>9.2f} {rate("slots_visited"):>9.2f} '
              f'{rate("soc_valid"):>7.2f} {rate("ap5_ppdu"):>14.2f}')
    print('PASS six R6 sessions, 126 anonymous slot deltas, 30 phase groups')


if __name__ == '__main__':
    main()
