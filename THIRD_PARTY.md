# 代码来源与许可

本项目自有新增代码采用 [GPL-2.0-only](LICENSE)。历史文件、第三方片段、补丁内的上游上下文及基于这些文件产生的衍生部分保留原作者声明和适用许可。文件头有更具体标识时以文件头为准。以下清单说明本仓库修改或引用的部分。

| 路径或用途 | 来源及许可 |
| --- | --- |
| `port/mx5300/patches/100-mx5300-nss.patch` | [OpenWrt PPE/NSS 的 nss-wifi-drv](https://github.com/JuliusBairaktaris/openwrt-ppe-nss/tree/618dace8e8c48f0ffbc206ba30a314d2915bc13d/package/kernel/nss-wifi-drv)，GPL-2.0-only |
| `port/mx5300/patches/210-mx5300-ath11k.patch`、`tests/tcl.c` | Linux ath11k，经 backports 7.2 和[上游 mac80211 补丁](https://github.com/JuliusBairaktaris/openwrt-ppe-nss/tree/618dace8e8c48f0ffbc206ba30a314d2915bc13d/package/kernel/mac80211)处理。相关代码保留 [BSD-3-Clause-Clear](LICENSES/BSD-3-Clause-Clear.txt) |
| `port/mx5300/patches/220-mx5300-ap-be.patch` | [OpenWrt wifi-scripts](https://github.com/JuliusBairaktaris/openwrt-ppe-nss/tree/618dace8e8c48f0ffbc206ba30a314d2915bc13d/package/network/config/wifi-scripts)，Copyright (C) 2024 OpenWrt.org，GNU GPL v2 |
| `patches/optional/kernel-7.3.8.set` | OpenWrt 目标的 Linux 内核构建配置，来自固定构建基线，Linux 内核按 GPL-2.0-only 分发 |
| 其他构建输入 | 上游及四个 feed 的仓库与提交列于 [source.json](config/source.json)。旧 ImageBuilder、工具链、包与索引的来源见 [inputs.json](config/inputs.json)。每个包按其上游许可处理 |

ath11k 源文件的版权声明如下。`core.h`、`mac.c`、`dp_rx.c`、`hal_tx.c` 采用第一项，`debugfs.c` 采用第二项，均有第三项。

- Copyright (c) 2018-2019 The Linux Foundation. All rights reserved.
- Copyright (c) 2018-2020 The Linux Foundation. All rights reserved.
- Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.

项目使用同型号量产固件作为行为比较对象。仓库没有复制原厂固件主体、逆向提取物、无线校准、专有二进制、预编译工具链或设备备份。构建过程中从各自上游取得的固件、包、商标和其他材料仍受其各自条款约束。项目许可不授予再分发这些材料的权利。
