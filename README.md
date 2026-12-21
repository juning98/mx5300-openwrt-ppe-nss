# Linksys MX5300 · OpenWrt PPE + NSS

给 **Linksys MX5300** 做的非官方 OpenWrt 适配。这里公开板级补丁、只读 LuCI 硬件加速页、构建脚本、离线测试和脱敏实测数据。核心问题是千兆局域网里，为什么单向能跑到 930 Mbps 左右，同时上传、下载时延迟却会明显升高。

[构建方法](BUILD.md) · [改动与取舍](docs/CHANGES.md) · [实测与原始数值表](docs/MEASUREMENTS.md) · [问题清单](docs/ISSUES.md) · [验证方法](docs/TESTING.md) · [参与测试](CONTRIBUTING.md)

## 先看版本和证据

| 版本 | 验证范围 | 可以得出的结论 |
| --- | --- | --- |
| R5、R6 | 同一台 MX5300 的局域网实测 | 48 个发流阶段内，NSS 描述符分配失败、入队失败、环满、建流错误 4 均无新增。双向满载的排队和分配不均仍存在 |
| 216960-R7 | 沿用已归档的 7.3.8 ImageBuilder 和工具链，离线构建与回归 | 减少常驻统计、热路径重复工作和默认轮询。尚无 R7 实机吞吐或稳定性结论 |
| 216960-R7-source | 独立的全源码构建入口 | 面向社区复现。工具链、包来源及签名可以与归档版不同，详见[构建说明](BUILD.md) |

R6 低负载时，到本地网关的 960 次探测全部成功，P95 为 2 ms。四流同时收发时，三轮成功探测的 P95 中位数升到 207 ms，下载只分到约 20%。另有一台 2.4 GHz 终端周期性重连。单台设备的短时结果无法覆盖所有家庭、终端和宽带线路。

![R6 五个连续的双向对照，下载份额与延迟随负载变化](docs/r6-duplex.svg)

上图为同一轮发送端控速对照。所有轮次见[脱敏表格](docs/data/wifi.csv)。另用 600 个快照[复算 R6 统计开销](docs/OVERHEAD.md)，通知分类约每秒 755 次，发流前后差异很小。

## 快速复核

使用 Linux、Python 3 和 Node.js，在仓库根目录运行。以下命令不连接路由器。

```sh
python3 -B tests/summary.py
python3 -B tests/overhead.py
python3 -B scripts/plot.py --check
python3 -B tests/audit.py
node tests/view.js
```

- [NSS 驱动](port/mx5300/patches/100-mx5300-nss.patch)涉及状态通知长度、内部双射频资源、启动保护、桥接优先级与错误计数。
- [ath11k](port/mx5300/patches/210-mx5300-ath11k.patch) 和 [hostapd 生成器](port/mx5300/patches/220-mx5300-ap-be.patch)涉及聚合、发送调度、HE 能力与混合终端。
- [rpcd](src/mx5300.c) 和 [LuCI](files/www/luci-static/resources/view/status/mx5300.js) 提供按需状态读取与独立的连接表查询。R7 默认进入页面读一次。
- [数据表](docs/data/wifi.csv)保留全部 48 个阶段，包括异常轮次。欢迎用其他 MX5300、客户端和负载做[对照测试](CONTRIBUTING.md)。

## 使用范围

仅针对 `linksys,mx5300`，目标为 `qualcommax/ipq807x`，内核 FIT 上限 6 MiB。项目以 [OpenWrt PPE/NSS](https://github.com/JuliusBairaktaris/openwrt-ppe-nss) 的固定提交为基础。`216960` 标识同型号原厂行为参考版本。本仓库与 Linksys、Qualcomm 及 OpenWrt 官方没有隶属关系。

仓库不提供刷机包、设备密钥、校准数据、原厂镜像、逆向提取物或私人配置。构建仍依赖上游的专有固件。所有设备操作都需自行确认机型、镜像类型、当前分区及独立恢复手段。切勿把开发镜像用作原厂首次安装包，或跨版本混装内核模块。

本项目自有新增代码按 [GPL-2.0-only](LICENSE) 发布。第三方代码及衍生部分保留原许可，详见[来源与许可](THIRD_PARTY.md)。

English: Unofficial MX5300 board patches, a read-only status page, build and regression tools, and anonymized benchmarks. Hardware results refer to R5/R6 only. R7 is an offline-tested candidate. No factory image or proprietary firmware is hosted here.
