# v0.1.0 — 小米6 大核 2.09GHz 预编译内核发布  
# v0.1.0 — Xiaomi Mi 6 Gold-Cluster 2.09 GHz Prebuilt Kernel Release

> 完整文档 / Full documentation: [`README.md`](README.md)（中文） · [`README.en.md`](README.en.md)（English）  
> 刷机教程 / Flashing guide: [`FLASHING.md`](FLASHING.md)（中英双语 / bilingual）  
> 免责声明 / Disclaimer: [`DISCLAIMER.md`](DISCLAIMER.md)（中英双语 / bilingual）

---

## 中文

首个**预编译成品**版本：不用自己编译，下载即可刷。

### 这是什么

Xiaomi Mi 6（sagit / MSM8998）上游主线 **Linux 7.3.5** 完整内核 + 大核（Gold, cpu4-7）调频模块。
不碰 OSM（不启用 sequencer/微码），通过 **CPRh 开环调压 + 直写 perfcl PLL `L_VAL` + 切 APCS RCG 源**，
把大核从开机默认约 307 MHz 推到 **2092.8 MHz**（实测 418 MIT/s，约 7 倍）。
同时修正 DTB `capacity-dmips-mhz`（Gold 1536 / Silver 1024），调度器 capacity 变为 1024 / 682。

### 测试机配置

- 设备：Xiaomi Mi 6（sagit），Qualcomm Snapdragon 835（MSM8998），Adreno 540
- 内存/存储：6 GB LPDDR4X / 128 GB UFS 2.1
- 分区：rootfs `/dev/sda17`（ext4）；boot `/dev/sde40`（64 MB，PARTNAME=boot）
- 系统/内核：Debian 13 (Trixie) arm64；上游 Linux 7.3.5 + 仓库 DTS/配置/补丁
- 引导：bootloader 已解锁；boot 分区设备内 `dd` 刷入（fastboot 通道亦验证）

### 下载成品（仓库 `prebuilt/`，同样附在本 Release）

| 文件 | 大小 | 说明 |
|---|---|---|
| `boot-full-20261217.img` | 15.8 MB | **可直接刷的 boot 镜像**（完整内核） |
| `Image.gz-dtb` | 15.8 MB | 完整内核镜像（Image.gz + sagit DTB） |
| `goldclk.ko` | 10.4 KB | 大核调频模块（`insmod goldclk.ko idx=24`） |
| `plltry.ko` / `osmfull.ko` | 14.9 / 30.2 KB | 寄存器探针（实验用） |
| `modules.tar.gz` | 22.4 MB | 本次内核完整模块 `lib/modules/7.3.5/` |
| `config-7.3.5`、`patch-report.txt`、`build-info.txt`、`SHA256SUMS` | 小文件 | 配置、补丁记录、构建信息、校验 |

校验：`prebuilt/boot-full-20261217.img` SHA256 = `e6d5903d8795556413c793802fdd4da90431d4181fc50f2ea434b274c3d27cd0`。

### 刷机（精简步骤，完整双语教程见 `FLASHING.md`）

1. **备份当前 boot 分区**（必须）：
   `for b in /sys/class/block/sd*; do n=$(basename $b); p=$(grep PARTNAME $b/uevent|cut -d= -f2); echo "$n $p"; done`
   确认 `sde40=boot` 后：`dd if=/dev/sde40 of=/root/boot-backup.img bs=4096 conv=fsync && sync`
2. **刷入（二选一）**：
   - fastboot：关机后按住 **音量下+电源** 进 fastboot，`fastboot flash boot boot-full-20261217.img && fastboot reboot`
   - 设备内 dd：`dd if=boot-full-20261217.img of=/dev/sde40 bs=4096 conv=fsync && sync && reboot`（**别写错分区**）
3. **首次启动**：OSM disabled 干净开机态，Gold 默认 ~307 MHz（正常，不是失败）。
4. **开启 2.09 GHz 大核**：`cp goldclk.ko /usr/local/lib/osm/goldclk.ko && insmod /usr/local/lib/osm/goldclk.ko idx=24`，
   `dmesg | grep goldclk` 看到 `L=0x6d`、`STAT=0x10000` 即生效；档位 15/20/24 = 1.4/1.785/2.09 GHz。
5. **回滚**：`fastboot flash boot boot-backup.img`（或 dd 写回备份）；仅关大核：`rmmod goldclk` + 重启。
6. **兼容性**：`boot-full-20261217.img` cmdline 为 `root=/dev/sda17`、空 ramdisk，**只适用于本项目的 Debian 13 rootfs 布局**；Android/MIUI 或其他布局请勿直刷，请用 `scripts/replace_kernel.py` 基于你自己的 boot.img 重新打包。
7. 排错表（fastboot 不识别 / 黑屏 / 模块格式错误 / WiFi 缺失 / 过热）见 `FLASHING.md`。

### 实测数据

| 档位 `idx` | 频率 | 电压 | 吞吐 |
|---|---|---|---|
| 24 | 2092.8 MHz | 1050 mV | 415.6–418.0 MIT/s（15 s 满载 34.9 °C） |
| 20 | 1785.6 MHz | 983 mV | 354.4 MIT/s |
| 15 | 1401.6 MHz | 900 mV | 278.0 MIT/s |
| 默认 | ~307 MHz | — | 59.8 MIT/s |

Silver 簇不受影响（308.3 MIT/s），8 核在线，WiFi 正常，温度 34–35 °C。仅单台设备短时验证，长期稳定性未测。

### 免责声明摘要（全文见 `DISCLAIMER.md`）

- **实验性 PoC，按 GPL-2.0 “按现状”提供，无任何担保**；不是稳定驱动/消费级产品。
- 固定频率、**无 DVFS、无温控降频**、CPRh 开环 900–1050 mV；存在**挂死、变砖、数据丢失、过热、硬件永久损坏、保修失效**风险，**后果自负**。
- 仅限你本人拥有、已解锁 bootloader、已备份并确认可恢复的设备；使用/刷机前务必阅读 `DISCLAIMER.md` 与 `FLASHING.md`。
- 与小米、高通、Linux 基金会等无任何关联；不含任何专有固件；遵守当地法律。

---

## English

First **prebuilt release**: download and flash — no compilation required.

### What this is

A complete upstream **Linux 7.3.5** kernel for Xiaomi Mi 6 (sagit / MSM8998) plus a Gold-cluster (cpu4-7) tuning module.
It never enables the OSM; instead it uses **CPRh open-loop voltage + direct perfcl PLL `L_VAL` write + APCS RCG source switch** to take the Gold cluster from the ~307 MHz boot default to **2092.8 MHz** (measured 418 MIT/s, ~7×).
DTB `capacity-dmips-mhz` is fixed too (Gold 1536 / Silver 1024 → capacities 1024 / 682).

### Tested machine configuration

- Device: Xiaomi Mi 6 (sagit), Qualcomm Snapdragon 835 (MSM8998), Adreno 540
- RAM / Storage: 6 GB LPDDR4X / 128 GB UFS 2.1
- Partitions: rootfs `/dev/sda17` (ext4); boot `/dev/sde40` (64 MB, PARTNAME=boot)
- OS / Kernel: Debian 13 (Trixie) arm64; upstream Linux 7.3.5 + repo DTS/config/patches
- Boot: unlocked bootloader; boot partition written on-device with `dd` (fastboot path also validated)

### Downloads (`prebuilt/` in repo, also attached to this Release)

| File | Size | Purpose |
|---|---|---|
| `boot-full-20261217.img` | 15.8 MB | **Flashable boot image** (complete kernel) |
| `Image.gz-dtb` | 15.8 MB | Complete kernel image (Image.gz + sagit DTB) |
| `goldclk.ko` | 10.4 KB | Gold tuning module (`insmod goldclk.ko idx=24`) |
| `plltry.ko` / `osmfull.ko` | 14.9 / 30.2 KB | Register probes (research only) |
| `modules.tar.gz` | 22.4 MB | Full modules for this kernel (`lib/modules/7.3.5/`) |
| `config-7.3.5`, `patch-report.txt`, `build-info.txt`, `SHA256SUMS` | small | Config, patch log, build info, checksums |

Verify: `boot-full-20261217.img` SHA256 = `e6d5903d8795556413c793802fdd4da90431d4181fc50f2ea434b274c3d27cd0`.

### Flashing (short version; full bilingual guide in `FLASHING.md`)

1. **Back up your current boot partition (mandatory)** — find the partition whose `PARTNAME=boot` (on this device `/dev/sde40`), then `dd if=/dev/sde40 of=/root/boot-backup.img bs=4096 conv=fsync && sync`.
2. **Flash** (either):
   - fastboot: hold **Volume Down + Power** to enter fastboot, then `fastboot flash boot boot-full-20261217.img && fastboot reboot`
   - on-device dd: `dd if=boot-full-20261217.img of=/dev/sde40 bs=4096 conv=fsync && sync && reboot` (**never guess the partition**)
3. **First boot**: clean OSM-disabled state, Gold runs at ~307 MHz by default (expected).
4. **Enable 2.09 GHz**: `cp goldclk.ko /usr/local/lib/osm/goldclk.ko && insmod /usr/local/lib/osm/goldclk.ko idx=24`; `dmesg | grep goldclk` should show `L=0x6d`, `STAT=0x10000`. Profiles 15/20/24 = 1.4/1.785/2.09 GHz.
5. **Rollback**: `fastboot flash boot boot-backup.img` (or dd the backup back); tuning off only: `rmmod goldclk` + reboot.
6. **Compatibility**: `boot-full-20261217.img` has cmdline `root=/dev/sda17` and an empty ramdisk — **only for this project's Debian 13 rootfs layout**. Do not flash on Android/MIUI or other layouts; repack with `scripts/replace_kernel.py` using your own boot.img.
7. Troubleshooting table (fastboot not detected / black screen / invalid module / missing WiFi / overheating) is in `FLASHING.md`.

### Measured data

| `idx` | Frequency | Voltage | Throughput |
|---|---|---|---|
| 24 | 2092.8 MHz | 1050 mV | 415.6–418.0 MIT/s (15 s full load 34.9 °C) |
| 20 | 1785.6 MHz | 983 mV | 354.4 MIT/s |
| 15 | 1401.6 MHz | 900 mV | 278.0 MIT/s |
| default | ~307 MHz | — | 59.8 MIT/s |

Silver unaffected (308.3 MIT/s), 8 cores online, WiFi working, 34–35 °C. Single-device short test only; long-term stability not validated.

### Disclaimer summary (full text in `DISCLAIMER.md`)

- **Experimental PoC, provided "AS IS" under GPL-2.0 with NO warranty**; not a stable driver or consumer product.
- Fixed frequency, **no DVFS, no thermal throttling**, CPRh open-loop 900–1050 mV; risk of **hangs, brick, data loss, overheating, permanent hardware damage, void warranty** — **you bear all risk**.
- For your own device only, unlocked bootloader, backup made and recovery verified. Read `DISCLAIMER.md` and `FLASHING.md` before use.
- Not affiliated with Xiaomi, Qualcomm, the Linux Foundation, etc.; no proprietary firmware included; comply with local laws.

### Repository contents

- `prebuilt/`: the artifacts above + usage guide
- `FLASHING.md`: bilingual flashing guide · `DISCLAIMER.md`: bilingual disclaimer · `README.md` / `README.en.md`: Chinese / English docs
- `goldclk.c`, `plltry.c`, `osmfull.c`: module sources (GPL-2.0-only)
- `kernel/` + `scripts/build-kernel.sh` + `scripts/replace_kernel.py`: complete kernel build recipe & boot repacker
- `docs/`: register-level research notes · `LICENSE` GPL-2.0 · `NOTICE` attribution
