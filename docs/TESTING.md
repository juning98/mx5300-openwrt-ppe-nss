# 离线验证与限制

在仓库根目录执行。请不要用 `python -O` 或 `PYTHONOPTIMIZE` 关闭断言。先读[构建说明](../BUILD.md)，选定 A 全源码路径或 B 归档路径。以下命令都不需要访问路由器。

## 1. 不需要固件的检查

```sh
python3 -B tests/audit.py
python3 -B tests/summary.py
python3 -B tests/overhead.py
python3 -B scripts/plot.py --check
node tests/view.js
```

分别检查精简后保留的接口、语法与默认配置，48 个实测阶段的数值和边界、600 个快照归并后的统计开销、首页图表与 CSV 的一致性，以及模拟 LuCI 中的数据回退、计数重置、查询权限、手动刷新、可见性、并发与离页行为。模拟页面不能覆盖所有浏览器或实际主题。

## 2. 在编译结果上运行

全源码版设 `work="$PWD/.build/source/openwrt"`、`root="$PWD/.build/source/inspect/root"`、`tc="$work/staging_dir"`。归档版将 `work` 设为构建输出中打印的绝对工作目录，`root="$work/inspect/root"`、`tc="$work/tc"`。复用外部工具链时将 `tc` 改为相应目录，并导出 `TOOLCHAIN="$tc"`。

```sh
python3 -B tests/audit.py --work "$work" --root "$root"
python3 -B tests/priority.py "$work"
python3 -B tests/he.py "$work"
```

- `audit.py` 检查补丁实际应用后的启动、错误与状态分发、最终镜像关键字符串、文件和缺失项。这些是结构检查，不能排除所有运行时问题。
- `priority.py` 从编译树提取实际函数，模拟 DMA、环和寄存器，在宿主机 ASan/UBSan 和 ARM64 用户态分别验证 172,032 个接收、66,048 个提交用例，覆盖八个忙环回收分支，以及 1,966,080 项 TCL 分类。
- `he.py` 反向应用补丁并核对五个基线文件哈希，比较关联与速率掩码逻辑。在两种执行环境中各测试 3,456 种 HE 选择、132,354 组终端构成与 AC、47 类不得修改的帧和 40,000 个有边界的合成 IE / 长度变化。
- `footprint.sh` 编译仅含目标结构尺寸的对象，不加载模块。示例如下，适用于从头编译内核的 B 路径。A 路径也可以传入实际内核构建目录和 `"$work/package/kernel/nss-wifi-drv/src"`。

```sh
bash tests/footprint.sh "$work/kernel/linux-7.3.8" "$tc" \
  "$work/drivers/combined/package/kernel/nss-wifi-drv/src"
```

## 3. 只在隔离的测试虚拟机运行

以下三组脚本在一次性 Linux x86-64 虚拟机里复制可信的 ARM64 根文件系统，使用 `sudo -n chroot`，需要可运行静态 ARM64 用户态的 binfmt / QEMU。不要在生产主机或实际路由器执行。只使用自己构建的可信产物。禁止在测试根里挂载主机设备、真实 MTD、proc 或 sysfs。chroot 本身不提供完整的安全隔离。

```sh
python3 -B tests/status.py "$root" "$PWD/.build/status-test"
python3 -B tests/edca.py "$root"
```

`status.py` 检查 S19 对两个平台射频的识别、异常与手工覆盖、失败保护，并用镜像中的 ubus、rpcd 读取合成的 32 个 VDEV、4 个池、64 位增量、格式错误、老数据及超时。`edca.py` 用实际 ARM64 ucode 比较 20 组上游与精简版 AP 配置，覆盖显式零值、别名、自定义覆盖及缺失标记。

额外的 `bash tests/upgrade.sh "$R6" "$R7" "$root"` 要求保有匹配摘要的归档 R6 和同源 R7。用镜像中的 `sysupgrade -T` 进行机型正反校验，比较合成配置在压缩与未压缩备份中的恢复，以及全新配置生成。未连接闪存，隔离环境会报告缺少 fw_env 和 NVMEM。公开仓库不分发这些二进制输入。

## 4. ARM64 虚拟内核中的模块装卸

归档版额外运行下列测试，需安装 `qemu-system-aarch64` 并准备支持 QEMU virt 的 ARM64 易失内核。内核须与被测模块版本、配置和导出符号兼容，不能直接用路由器 FIT。此次测试所用的实验 kernel Image 的 SHA-256 为 `a406cc75da8d88dfe45e7be01b7d2a70176d3f6b6641bccaf9c2dc0bf82c2279`，未随仓库分发。

```sh
bash tests/initrd.sh "$root" "$tc" "$PWD/.build/virt"
bash tests/run-arm.sh "$VIRT_IMAGE" "$PWD/.build/virt/core.cpio.gz" "$PWD/.build/virt-serial.log"
```

无磁盘、无网卡、无物理射频。归档版实测 112 次 NSS 装卸、5 组完整模块组合，未见内核告警、Oops 或未解析符号。无法覆盖真实固件握手、收发、DMA 时序、数据面硬件或掉电恢复。

## 5. 已验证范围

B 路径已通过上述源码、镜像、数据、页面、ARM64 用户态、隔离配置恢复和虚拟内核检查。参见[静态差异](CHANGES.md)。这些结果不自动适用于不同来源的内核、包或硬件。后续实机对照见[问题清单](ISSUES.md)。
