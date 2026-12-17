# prebuilt/ — 预编译成品（免编译直接用）

构建时间：2026-12-17（sagit-build VM，Linux 7.3.5 + Mi 6 sagit）
构建来源：本仓库 `kernel/` 的 DTS/配置/补丁 + `scripts/build-kernel.sh`（上游 linux-7.3.5 源码）
校验：`SHA256SUMS`

| 文件 | 大小 | SHA256 | 用途 |
|---|---|---|---|
| `Image.gz-dtb` | 15.8 MB | `982d9ff3…` | 完整可启动内核（gzip Image + Mi 6 DTB，DTB 容量已修正 1024/1536） |
| `boot-full-20261217.img` | 15.8 MB | `e6d5903d…` | **可直接刷的 boot 镜像**（替换内核后的完整 Android bootimg，ramdisk/cmdline 沿用） |
| `goldclk.ko` | 10.4 KB | `a4282eea…` | 核心调频模块（CPRh 开环调压 + 直写 PLL `L_VAL` + RCG 切源，OSM 保持关闭） |
| `plltry.ko` / `osmfull.ko` | 14.9 KB / 30.2 KB | 见 SHA256SUMS | 寄存器探针/研究模块（实验用，慎用） |
| `modules.tar.gz` | 22.4 MB | `43ea4477…` | 本次内核对应的完整内核模块（`lib/modules/7.3.5/`） |
| `config-7.3.5` | 327 KB | — | 完整 `.config`（defconfig + mi6.fragment） |
| `patch-report.txt` | 497 B | — | 补丁应用记录（0001/0002/0004–0009 APPLIED，0003 SKIPPED） |

完整 64 位哈希见 `SHA256SUMS`。

> 完整双语刷机教程见 [`../FLASHING.md`](../FLASHING.md)；免责声明见 [`../DISCLAIMER.md`](../DISCLAIMER.md)。
>
> ⚠️ 实验性 PoC，固定频率、无 DVFS/温控、CPRh 开环电压 900–1050 mV。
> 存在挂死 / 过热 / 器件损坏风险，后果自负，详见根目录 `README.md` 和 `LICENSE`。
> 刷机前务必备份原 boot 分区，并确认能通过 fastboot / 按键恢复。

## 1. 刷入完整内核

```sh
# 方式 A：fastboot（推荐）
fastboot flash boot boot-full-20261217.img
fastboot reboot

# 方式 B：在已启动的 Linux 里直接写 boot 分区（Mi 6 通常为 /dev/sde40，自行核对）
dd if=boot-full-20261217.img of=/dev/sde40 bs=4096 conv=fsync && sync && reboot
```

> 本机实测 boot 分区为 UFS LUN `sde40`（64 MB）。其他机器请先 `lsblk -o NAME,PARTLABEL` 或
> `/sys/class/block/*/uevent` 确认 `PARTNAME=boot` 再写。

重启后是干净开机态（OSM disabled）：Gold 约 307 MHz，Silver ~1.5 GHz；这是正常默认状态。
WiFi / 存储 / USB 等功能由内核 + 根文件系统模块提供；如遇模块版本不匹配，可用 `modules.tar.gz` 更新
（解压到 `/` 前先备份现有 `/lib/modules/7.3.5`）。

## 2. 开启 2.09 GHz 大核

```sh
# 安装模块并加载（按需选档）
cp goldclk.ko /usr/local/lib/osm/goldclk.ko    # 或任意路径
insmod /usr/local/lib/osm/goldclk.ko idx=24    # 2092.8 MHz / 1050 mV
# idx=15 -> 1401.6 MHz / 900 mV（保守）
# idx=20 -> 1785.6 MHz / 983 mV

dmesg | grep goldclk
# goldclk: start idx=24 mv=1050 rcg=0x500
# goldclk: CPRh mv=1050 step=174 ctl=0x9a200b1 ...
# goldclk: done RCG CMD=0x2 CFG=0x500 | PLL MODE=0x7 L=0x6d USER=0x9 STAT=0x10000
```

开机自动加载（示例 systemd 服务）：

```ini
# /etc/systemd/system/osm-gold.service
[Unit]
Description=Set gold cluster 2.09GHz (goldclk)
DefaultDependencies=no
After=sysinit.target
Before=multi-user.target
[Service]
Type=oneshot
RemainAfterExit=yes
TimeoutStartSec=30
ExecStart=/usr/sbin/insmod /usr/local/lib/osm/goldclk.ko idx=24
[Install]
WantedBy=multi-user.target
```

```sh
systemctl daemon-reload && systemctl enable osm-gold.service
```

换档：`rmmod goldclk && insmod goldclk.ko idx=15`（或 20）。
回滚：重启即回默认约 307 MHz；或用备份/原厂 boot 镜像刷回。

## 3. 验证与实测

| 档位 | 频率 | 电压 | 吞吐（mi6bench int） |
|---|---|---|---|
| 15 | 1401.6 MHz | 900 mV | 278.0 MIT/s |
| 20 | 1785.6 MHz | 983 mV | 354.4 MIT/s |
| **24** | **2092.8 MHz** | **1050 mV** | **415.6–418.0 MIT/s** |
| 开机默认 | ~307 MHz | — | 59.8 MIT/s |

15 s Gold 满载 34.9 °C，Silver 不受影响（308.3 MIT/s），8 核在线，WiFi 正常，0 固件崩溃。
仅短时测试，长期稳定性未验证。

## 4. 复现 / 自己编译

```sh
sh scripts/build-kernel.sh
# -> $HOME/kbuild/sagit-gold-osm-build/Image.gz-dtb
python3 scripts/replace_kernel.py <base-boot.img> Image.gz-dtb boot-new.img
```

完整说明见根目录 `README.md`、`kernel/README.md`。
