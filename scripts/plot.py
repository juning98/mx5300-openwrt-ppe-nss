#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Render the five consecutive R6 pacing stages as a self-contained SVG."""
import argparse
import csv
from decimal import Decimal
from pathlib import Path
from xml.sax.saxutils import escape

PROJECT = Path(__file__).resolve().parents[1]
SOURCE = PROJECT / 'docs/data/wifi.csv'
OUTPUT = PROJECT / 'docs/r6-duplex.svg'


def render():
    with SOURCE.open(encoding='ascii', newline='') as f:
        rows = [r for r in csv.DictReader(f) if r['run'] == 'R6-matched']
    if [r['phase'] for r in rows] != ['free_pre', 'at_440', 'at_450', 'at_460', 'free_post']:
        raise ValueError('Check R6 phase sequence')
    for r in rows:
        if (r['seconds'], r['streams'], r['timeout_ms']) != ('25', '4', '2000'):
            raise ValueError('Unexpected measurement parameters')
    ink, dim, muted = '#12233e', '#435672', '#73829a'
    up, down, orange = '#1b51a3', '#00766b', '#ae450e'
    elements = [
        '<svg xmlns="http://www.w3.org/2000/svg" width="1120" height="570" viewBox="0 0 1120 570" '
        'role="img" aria-labelledby="title desc">',
        '<title id="title">MX5300 R6 双向吞吐与本地网关延迟</title>',
        '<desc id="desc">五个连续的四流双向阶段。两次不限速阶段之间依次测试每方向 '
        '440、450、460 Mbps。长条为上行和下行吞吐，橙色圆点为成功探测的 P95。</desc>',
        '<style>text {font-family: "Microsoft YaHei","PingFang SC","Noto Sans CJK SC",'
        '"WenQuanYi Micro Hei",sans-serif;font-variant-numeric:tabular-nums}</style>'
    ]

    def rect(x, y, w, h, color, radius=0):
        elements.append(f'<rect x="{x:.2f}" y="{y}" width="{w:.2f}" height="{h}" '
                        f'fill="{color}" rx="{radius}"/>')

    def label(x, y, s, size=16, color=ink, weight=400, anchor='start'):
        elements.append(f'<text x="{x:.2f}" y="{y}" font-size="{size}" fill="{color}" '
                        f'font-weight="{weight}" text-anchor="{anchor}">{escape(str(s))}</text>')

    rect(0, 0, 1120, 570, '#ffffff', 15)
    label(36, 44, 'MX5300   /   R6', 17, up, 700)
    label(1084, 44, '5 GHz   ·   80 MHz   ·   TCP   ·   每段 25 秒', 16, dim, 400, 'end')
    label(36, 92, '双向满载时，下载份额变小，网关延迟上升', 29, ink, 700)
    label(36, 128, '同一轮四流双向测试，按时间顺序排列。只在发送端控制速率，路由器设置保持不变。', 17, dim)
    label(36, 179, '每方向目标', 16, dim, 700)
    rect(193, 165, 14, 14, up, 3)
    label(214, 178, '上传', 16, up, 700)
    rect(273, 165, 14, 14, down, 3)
    label(294, 178, '下载', 16, down, 700)
    label(349, 178, '接收端 Mbps', 15, dim)
    label(710, 179, '合计', 16, dim, 700, 'end')
    label(760, 179, '网关 RTT P95', 16, orange, 700)
    label(1078, 179, '未成功', 16, dim, 700, 'end')
    rect(36, 195, 1048, 1, '#dbe4ee')
    for i, r in enumerate(rows):
        y = 225 + 54*i
        a, b = float(r['up']), float(r['down'])
        latency = int(Decimal(r['p95']))
        name = (f"{int(float(r['target']))} Mbps" if r['target']
                else ('不限速 · 前' if i == 0 else '不限速 · 后'))
        if 0 < i < 4:
            rect(24, y-26, 1072, 53, '#f1f8f8')
        label(36, y+6, name, 17, ink, 700)
        rect(193, y-16, 435, 32, '#e6edf5', 3)
        x = 193
        for value, color in [(a, up), (b, down)]:
            width = value * .435
            rect(x, y-16, width, 32, color, 2)
            label(x+width/2, y+5, f'{value:.1f}', 15, '#ffffff', 700, 'middle')
            x += width
        label(710, y+6, f"{float(r['total']):.1f}", 17, ink, 700, 'end')
        stop = 760 + latency * .75
        rect(760, y-1, 150, 3, '#e7ebf1')
        rect(760, y-1, stop-760, 3, '#e9ad84')
        elements.append(f'<circle cx="{stop:.2f}" cy="{y}" r="6" fill="{orange}"/>')
        label(991, y+6, f'{latency} ms', 16, orange, 700, 'end')
        label(1078, y+6, r['missing'], 16, dim, 400, 'end')
    rect(36, 474, 1048, 1, '#dbe4ee')
    label(36, 508, '延迟仅统计成功回复。末列为未收到成功回复的次数，单次超时设置为 2,000 ms。', 16, dim)
    label(36, 538, '仅展示一次对照，负载总量与方向比例同时变化。各项单独四舍五入。', 15, muted)
    label(1084, 538, 'R6-matched   /   wifi.csv', 15, dim, 400, 'end')
    elements.append('</svg>')
    return '\n'.join(elements) + '\n'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    check = parser.parse_args().check
    svg = render().encode('utf-8')
    if check:
        if OUTPUT.read_bytes() != svg:
            raise SystemExit('Regenerate the chart with python3 -B scripts/plot.py')
        print('PASS chart agrees with R6-matched data')
    else:
        OUTPUT.write_bytes(svg)
