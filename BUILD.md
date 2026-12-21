# 在 Linux 构建 MX5300

两条路径共用同一套 [NSS、ath11k 和 AP 补丁](port/mx5300/patches)、[状态程序](src)和[覆盖文件](files)。建议新参与者从 **A 路径**开始。B 路径需要已经保存的历史输入。脚本只准备、编译、检查本地文件，不连接路由器。

## 准备

使用区分大小写的 Linux x86-64 文件系统、普通用户、无空格的绝对路径。下例按 Debian 13 写，建议给全源码构建预留至少 80 GiB 空间。可以在独立虚拟机里构建。依赖安装由管理员执行，后面的命令都在普通用户下运行。

```sh
sudo apt-get update
sudo apt-get install build-essential clang flex bison g++ gawk gcc-multilib gettext git \
  libncurses-dev libssl-dev python3 python3-setuptools python3-dev python3-venv rsync unzip \
  zlib1g-dev file wget libelf-dev libtool libtool-bin pkg-config gperf swig libzstd-dev \
  cmake patch time curl xz-utils zstd coreutils gzip perl tar diffutils ca-certificates \
  bc cpio squashfs-tools binutils qemu-user nodejs
git clone https://github.com/juning98/mx5300-openwrt-ppe-nss.git
cd mx5300-openwrt-ppe-nss
git rev-parse HEAD
python3 -B tests/audit.py
python3 -B tests/summary.py
node tests/view.js
```

## A · 从固定提交编译

[config/source.json](config/source.json) 锁定 OpenWrt 和 packages、LuCI、NSS、routing 四个 feed。`source.py` 要求新目录，逐项校验 Git 提交，应用驱动和配置补丁，用 `src-link` 固定 feed，再按上游 seed、[机型配置](config/mx5300.seed)及[包清单](config/packages.txt)运行 `make defconfig`。只有 ath11k 补丁在编译 backports 时才由 OpenWrt 应用，排在 NSS 的 919 后面。

```sh
export LC_ALL=C TZ=UTC
build="$PWD/.build/source"
ow="$build/openwrt"
python3 -B scripts/source.py "$build"
make -C "$ow" -j4 download
make -C "$ow" -j4
```

如果已在本地保存五份含相应提交的 Git 仓库，首条 Python 构建命令可增加 `--mirror /path/to/mirrors`。子目录名称须为 `openwrt`、`packages`、`luci`、`nss`、`routing`。源码包仍从 OpenWrt 指定的位置下载，也可预置已校验的 `dl/`。请保留哈希验证。若内存较少，用 `-j2` 或 `-j1`。遇到编译错误可在同一棵树内运行 `make -C "$ow" -j1 V=s` 查看首个实际出错的包。

构建完成后，按以下顺序校验。`--extract` 目标必须不存在。仅解包自己构建、来源可信的镜像。

```sh
set -eu
set -- "$ow"/bin/targets/qualcommax/ipq807x/*-linksys_mx5300-squashfs-sysupgrade.bin
test "$#" -eq 1 && test -s "$1"
python3 -B scripts/verify.py "$1" --extract "$build/inspect"
python3 -B tests/audit.py --work "$ow" --root "$build/inspect/root"
python3 -B tests/priority.py "$ow"
python3 -B tests/he.py "$ow"
cat "$build/inspect/root/usr/share/mx5300/build"
```

全源码版在构建时标为 `216960-R7-source`。状态程序经 OpenWrt 包系统编译，工具链、内核、包索引、签名和压缩布局可能与历史 ImageBuilder 不同。比较功能、补丁和测试时请保留构建标记与提交号。固定源码提交并不保证不同主机生成逐字节相同的镜像。

## B · 已有离线缓存的复编

归档参考版依赖 [Qualcommax NSS Builder](https://github.com/JuliusBairaktaris/Qualcommax_NSS_Builder/releases) 的特定 6 MiB ImageBuilder，以及当时的快照包。复查时部分下载地址已经失效，个别同名文件的内容也有变化。仓库只保留来源、文件名和 SHA-256。不要用新快照冒充旧包，尤其不要替换内核及模块的 ABI。

1. 按 [config/inputs.json](config/inputs.json) 的键放置 25 个输入，保留 `extra/`、`signed/` 层级。不要加入其他 APK。
2. 另在缓存根目录加入下表两个文件。内核规格保存在 [kernel-7.3.8.set](patches/optional/kernel-7.3.8.set)。
3. 从锁定的 Git 提交生成用于补丁的上游源码归档。已在 `config/upstream/` 放好正确归档时只做校验。`scripts/archive.py` 同样支持 `--mirror`，只需要其中的 `openwrt` 仓库。

| 文件 | SHA-256 |
| --- | --- |
| `linux-7.3.8.tar.xz` | `92e118f37ec9971bb20f91144cc5907fac4af7899f60109681ce2462e0e22eec` |
| `backports-7.2.tar.zst` | `6ec76a4cb0988b5382b2fc5053610a56ada90b8ef6a5a4f2807cd433badb9454` |
| `openwrt-ppe-nss-618dace8.tar.gz` | `a60ef26163d6092293eac96ad732576d0238645f2d827e96a61db4b2d9120ada` |

```sh
export CACHE="$PWD/cache"
python3 -B scripts/archive.py
python3 -B scripts/inputs.py "$CACHE"
JOBS=4 bash port/mx5300/build.sh
(cd output/MX5300-216960-R7 && sha256sum -c SHA256SUMS)
```

脚本会打印新的 `.build/oem-…` 工作目录，重建内核符号表，检查 APK、模块导入、原厂二进制摘要、分区与镜像。输出目录须为新目录，可用 `OUT` 指定。工作目录包含构建期间生成的临时签名私钥，严禁上传。不要在生产机运行离线升级回归。

归档版 R7 的本地参考值为 20,859,153 字节，SHA-256 为 `3364be84b5de10161a4e200135863308038509637281934af9f3a5385f6011d0`。该值只适用于 B 路径中的同一组输入。镜像未做实机验证。

## 核验边界

`verify.py` 检查元数据、CRC、FIT 内容及校验、ARM64、DTB、两套内核与根分区、ART 和 NVMEM 引用、端口、PPE 与 NSS 节点。还需分别检查驱动、启动脚本与配置迁移，见[验证说明](docs/TESTING.md)。这些检查无法替代真实无线射频、温升、供电、掉电恢复及长期运行测试。仓库没有自动刷写流程。
