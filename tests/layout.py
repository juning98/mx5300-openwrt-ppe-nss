# SPDX-License-Identifier: GPL-2.0-only
import os
from pathlib import Path


def layout(work):
    """Accept an ImageBuilder work directory or a compiled OpenWrt tree."""
    driver = 'package/kernel/nss-wifi-drv/src'
    ath = 'drivers/net/wireless/ath/ath11k'
    if (work / 'drivers/combined').is_dir():
        tc = Path(os.environ.get('TOOLCHAIN', work / 'tc')).resolve(strict=True)
        return work / 'drivers/combined' / driver, work / 'radio/backports-7.2' / ath, tc
    candidates = [p for p in work.glob('build_dir/target-*/linux-*/**/backports-7.2')
                  if (p / ath / 'mac.c').is_file()]
    if len(candidates) != 1:
        raise SystemExit('Supply a built, single-target OpenWrt tree or a locked build work directory')
    return work / driver, candidates[0] / ath, work / 'staging_dir'
