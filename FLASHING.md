# 刷机教程 / Flashing Guide（中英双语 · Bilingual）

适用于预编译发布 `v0.1.0` 的 `prebuilt/boot-full-20261217.img` 与 `prebuilt/goldclk.ko`。

> **先读免责声明**：[`DISCLAIMER.md`](DISCLAIMER.md)。本文操作属于高风险实验（解锁 bootloader、替换内核、固定频率/开环调压），
> 可能导致挂死、变砖、过热、数据丢失或硬件损坏，**风险完全由你自行承担**。
> **Read the disclaimer first**: [`DISCLAIMER.md`](DISCLAIMER.md). High-risk experiment (unlocked bootloader, kernel replacement,
> fixed frequency / open-loop voltage). May cause hangs, brick, overheating, data loss or hardware damage — **at your own risk**.

---

## 中文

### 1. 测试机配置

| 项目 | 配置 |
|---|---|
| 设备 | Xiaomi Mi 6（代号 **sagit**） |
| SoC | Qualcomm Snapdragon 835（**MSM8998**）：4× Kryo 280 Gold + 4× Kryo 280 Silver |
| GPU | Adreno 540 |
| 内存 | 6 GB LPDDR4X |
| 存储 | 128 GB UFS 2.1；rootfs 在 `/dev/sda17`（ext4，约 112 GiB）；**boot 分区 `/dev/sde40`**（64 MB，`PARTNAME=boot`） |
| 屏幕 | 5.15 英寸 1920×1080 |
| 系统 | **Debian 13 (Trixie) arm64**（用户数据分区内 rootfs） |
| 内核 | 上游 **Linux 7.3.5**（mainline）+ 本仓库 `kernel/` 的 DTS / defconfig / fragment / 补丁；配置见 `prebuilt/config-7.3.5` |
| 引导 | bootloader 已解锁；boot 分区由设备内 `dd` 刷入（首次验证也使用 fastboot 通道） |
| 网络 | USB NCM gadget（`usb0`）+ WCN3990 WiFi（固件在 rootfs，不在仓库） |
| CPU 调度/频率 | 开机默认 OSM disabled：Gold ~307 MHz、Silver ~1545–1552 MHz；`goldclk.ko idx=24` 后 Gold **2092.8 MHz @ 1050 mV**；capacity Silver 1024 / Gold 682（DTB `1536` 修正后） |
| 实测 | Gold 415.6–418.0 MIT/s，Silver 308.3 MIT/s；15 s Gold 满载 34.9 °C；8 核在线；0 WiFi 固件崩溃；仅短时验证 |
| 工具 | fastboot（Android platform-tools）或 root shell + `dd`；主机侧另有 `shasum`/`sha256sum` |

### 2. 前置条件

- [ ] 设备是 **Xiaomi Mi 6 (sagit / MSM8998)**，bootloader 已解锁（fastboot 可用）。
- [ ] 你的 rootfs 布局与本测试机一致：**Debian 13 arm64 rootfs 在 `/dev/sda17`**。
  `boot-full-20261217.img` 的内核 cmdline 为 `root=/dev/sda17 rootwait rw ...`，ramdisk 为空——**不要刷到 Android/MIUI 或其他分区布局的设备上**（其它布局请用 `scripts/replace_kernel.py` 基于你自己的 boot.img 重新打包）。
- [ ] 已下载并校验 `boot-full-20261217.img`（见下）。
- [ ] **已备份当前可启动的 boot 分区**，并知道如何通过 fastboot 或按键恢复。
- [ ] 设备电量充足（建议 >50%），用数据线连接电脑。

### 3. 下载与校验

从仓库 `prebuilt/` 或 [Releases v0.1.0](https://github.com/walker83/sagit-gold-osm/releases/tag/v0.1.0) 下载：

- 必刷：`boot-full-20261217.img`
- 开机后启用大核：`goldclk.ko`（与本次内核配套编译，不要混用其他版本）
- 可选：`modules.tar.gz`（完整内核模块）、`SHA256SUMS`、`config-7.3.5`

```sh
# macOS / Linux
shasum -a 256 boot-full-20261217.img        # macOS
sha256sum boot-full-20261217.img            # Linux
# 必须等于：e6d5903d8795556413c793802fdd4da90431d4181fc50f2ea434b274c3d27cd0
```

校验 `SHA256SUMS` 全量：`cd prebuilt && shasum -a 256 -c SHA256SUMS`。

### 4. 备份 boot 分区（务必做）

**方式 A：设备当前 Linux 可启动时**

```sh
# 找出 PARTNAME=boot 的分区（本机为 sde40）
for b in /sys/class/block/sd*; do
  n=$(basename "$b"); p=$(grep PARTNAME "$b/uevent" | cut -d= -f2)
  echo "$n $p $(cat $b/size)"
done

# 备份到 rootfs（示例路径 /root/boot-backup.img）
dd if=/dev/sde40 of=/root/boot-backup.img bs=4096 conv=fsync && sync
sha256sum /root/boot-backup.img
```

**方式 B：从 fastboot 只读回读（如支持）**  
部分设备不支持 `fastboot fetch`；若不可用，请使用已有的可启动备份或厂商原厂 boot 镜像。

> ⚠️ **分区号千万不要猜**。写错分区（例如写到 bootloader/userdata）可能直接变砖。务必先用 `PARTNAME=boot` 确认。

### 5. 刷入方法 A：fastboot（推荐）

1. 关机：长按电源键选择关机（或 `poweroff`）。
2. 进入 **fastboot 模式**：按住 **音量下 + 电源键**，出现 fastboot 界面（兔子/字样）后松手。
3. 数据线连电脑，确认设备被识别：

```sh
fastboot devices
# 应输出一行序列号 + fastboot
```

4. 刷入 boot 并重启：

```sh
fastboot flash boot boot-full-20261217.img
# 期望看到：Sending 'boot' ... OKAY / Writing 'boot' ... OKAY / Finished
fastboot reboot
```

> 若 `fastboot devices` 为空：换数据线/USB 口；macOS 安装 platform-tools；Linux 检查 udev 规则/当前用户权限。

### 6. 刷入方法 B：设备内 `dd`（无需 fastboot）

在已启动的 Debian（root shell）里执行：

```sh
# 再次确认 boot 分区是 /dev/sde40（PARTNAME=boot，64MB）
dd if=/boot-full-20261217.img of=/dev/sde40 bs=4096 conv=fsync
sync
reboot
```

> 只写 boot 分区，不要碰其他分区。写完必须 `sync` 再重启。

### 7. 首次启动与开启 2.09 GHz 大核

刷完重启后是**干净开机态**：OSM 保持 disabled，Gold 默认约 **307 MHz**（正常，不是失败）。

```sh
# 1) 确认新内核已生效
uname -r                         # 7.3.5
cat /sys/devices/system/cpu/cpu4/cpu_capacity   # 1024
cat /sys/devices/system/cpu/cpu0/cpu_capacity   # 682

# 2) 安装并加载调频模块（prebuilt/goldclk.ko 与本内核配套）
cp goldclk.ko /usr/local/lib/osm/goldclk.ko
chmod 644 /usr/local/lib/osm/goldclk.ko
insmod /usr/local/lib/osm/goldclk.ko idx=24     # 2092.8 MHz / 1050 mV

# 3) 验证
dmesg | grep goldclk
# 期望：goldclk: start idx=24 mv=1050 rcg=0x500
#       goldclk: CPRh mv=1050 step=174 ctl=0x9a200b1 ...
#       goldclk: done RCG CMD=0x2 CFG=0x500 | PLL MODE=0x7 L=0x6d USER=0x9 STAT=0x10000
```

- 档位：`idx=15` → 1401.6 MHz / 900 mV（保守）；`idx=20` → 1785.6 MHz / 983 mV；`idx=24` → 2092.8 MHz / 1050 mV。
- 换档：`rmmod goldclk && insmod /usr/local/lib/osm/goldclk.ko idx=20`。
- 开机自动加载（可选，systemd）：

```ini
# /etc/systemd/system/osm-gold.service
[Unit]
Description=Set gold cluster frequency (goldclk)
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

> 若你的 rootfs 里已经有旧的 `osm-gold.service`，把其中路径/参数改为新的 `goldclk.ko idx=24` 即可。
> 注意：mainline 无 cpufreq 驱动，没有 `scaling_cur_freq` 可看；用 `dmesg` 和实际吞吐验证。

### 8. 回滚 / 恢复

- **仅关大核**：`rmmod goldclk` 会保留当前寄存器状态；**重启** 即回默认约 307 MHz。若启用了 `osm-gold.service`，先 `systemctl disable --now osm-gold.service`。
- **内核回滚**：用备份刷回：
  ```sh
  # fastboot
  fastboot flash boot boot-backup.img && fastboot reboot
  # 或设备内 dd
  dd if=/root/boot-backup.img of=/dev/sde40 bs=4096 conv=fsync && sync && reboot
  ```
- **设备挂死/黑屏**：长按电源键 10–15 秒强制重启；尝试进 fastboot 刷回备份 boot（或原厂 boot）。若仍无反应，用 EDL/9008 等该机型的官方恢复手段（自备，不在本文范围）。

### 9. 故障排查

| 现象 | 处理 |
|---|---|
| `fastboot devices` 无输出 | 换线/换口；确认驱动/platform-tools；Linux 检查 udev 权限；重新按键进 fastboot |
| 刷完黑屏/无法启动 | 校验 SHA256；确认镜像刷到 boot 分区；长按电源强制重启；fastboot 刷回 `boot-backup.img` |
| `insmod: invalid module format` | 模块与内核不匹配：必须用本次 `prebuilt/goldclk.ko`，或对目标内核树重编 |
| 大核只有 ~307 MHz | 确认 `idx=24` 已加载；确认没有其他服务 enable OSM（`0x179c3004=1`）或写 `perf_state`；看 `dmesg | grep goldclk` 的 PLL `L` 与 `STAT=0x10000` |
| WiFi 不可用 | 仓库**不含固件**；确认 rootfs `/lib/firmware` 有 WCN3990 固件；必要时用 `modules.tar.gz` 更新 `/lib/modules/7.3.5`（先备份） |
| 异常发热/死机 | 立即 `rmmod goldclk` 或重启，并刷回备份 boot；不要长期满载 2.09 GHz |

**免责声明再次提醒**：本教程为实验性质，按 GPL-2.0 “按现状”提供、无任何担保；按 [`DISCLAIMER.md`](DISCLAIMER.md) 执行，风险自负。

---

## English

### 1. Tested machine configuration

| Item | Configuration |
|---|---|
| Device | Xiaomi Mi 6 (codename **sagit**) |
| SoC | Qualcomm Snapdragon 835 (**MSM8998**): 4× Kryo 280 Gold + 4× Kryo 280 Silver |
| GPU | Adreno 540 |
| RAM | 6 GB LPDDR4X |
| Storage | 128 GB UFS 2.1; rootfs on `/dev/sda17` (ext4, ~112 GiB); **boot partition `/dev/sde40`** (64 MB, `PARTNAME=boot`) |
| Display | 5.15-inch 1920×1080 |
| OS | **Debian 13 (Trixie) arm64** (rootfs on userdata partition) |
| Kernel | Upstream **Linux 7.3.5** (mainline) + this repo's `kernel/` DTS / defconfig / fragment / patches; config: `prebuilt/config-7.3.5` |
| Boot | Unlocked bootloader; boot partition written via `dd` on-device (fastboot path also validated) |
| Network | USB NCM gadget (`usb0`) + WCN3990 WiFi (firmware in rootfs, not in repo) |
| CPU frequency | Default (OSM disabled): Gold ~307 MHz, Silver ~1545–1552 MHz; with `goldclk.ko idx=24`: Gold **2092.8 MHz @ 1050 mV**; capacities Silver 1024 / Gold 682 (after DTB `1536` fix) |
| Results | Gold 415.6–418.0 MIT/s, Silver 308.3 MIT/s; 15 s Gold full-load 34.9 °C; 8 cores online; 0 WiFi firmware crash; short test only |
| Tools | fastboot (Android platform-tools) or root shell + `dd`; host `shasum`/`sha256sum` |

### 2. Prerequisites

- [ ] Xiaomi Mi 6 (**sagit / MSM8998**) with an **unlocked bootloader** (fastboot works).
- [ ] Your rootfs layout matches the tested machine: **Debian 13 arm64 rootfs on `/dev/sda17`**.
  `boot-full-20261217.img` has kernel cmdline `root=/dev/sda17 rootwait rw ...` and an empty ramdisk — **do NOT flash it on Android/MIUI or other partition layouts** (for other layouts, repack with `scripts/replace_kernel.py` using your own boot.img as template).
- [ ] You have downloaded and verified `boot-full-20261217.img` (below).
- [ ] **You have backed up a working boot partition** and know how to restore via fastboot or hardware keys.
- [ ] Battery >50%; USB data cable connected to a computer.

### 3. Download & verify

Download from `prebuilt/` or [Releases v0.1.0](https://github.com/walker83/sagit-gold-osm/releases/tag/v0.1.0):

- Required: `boot-full-20261217.img`
- To enable the Gold cluster after boot: `goldclk.ko` (built against this exact kernel — do not mix versions)
- Optional: `modules.tar.gz`, `SHA256SUMS`, `config-7.3.5`

```sh
shasum -a 256 boot-full-20261217.img        # macOS
sha256sum boot-full-20261217.img            # Linux
# must equal: e6d5903d8795556413c793802fdd4da90431d4181fc50f2ea434b274c3d27cd0
```

Verify all files: `cd prebuilt && shasum -a 256 -c SHA256SUMS`.

### 4. Back up the boot partition (mandatory)

**Option A — while the current Linux system boots:**

```sh
# find the partition with PARTNAME=boot (on this device: sde40)
for b in /sys/class/block/sd*; do
  n=$(basename "$b"); p=$(grep PARTNAME "$b/uevent" | cut -d= -f2)
  echo "$n $p $(cat $b/size)"
done

dd if=/dev/sde40 of=/root/boot-backup.img bs=4096 conv=fsync && sync
sha256sum /root/boot-backup.img
```

**Option B — read back via fastboot (if supported).**  
Some devices do not support `fastboot fetch`; if unavailable, use a known-good boot image you already have.

> ⚠️ **Never guess the partition number.** Writing to the wrong partition (e.g. bootloader/userdata) can hard-brick the phone. Confirm `PARTNAME=boot` first.

### 5. Flashing — Method A: fastboot (recommended)

1. Power off (hold Power → power off, or run `poweroff`).
2. Enter **fastboot mode**: hold **Volume Down + Power** until the fastboot screen appears, then release.
3. Connect USB and check detection:

```sh
fastboot devices
# should print one line: <serial>	fastboot
```

4. Flash boot and reboot:

```sh
fastboot flash boot boot-full-20261217.img
# expect: Sending 'boot' ... OKAY / Writing 'boot' ... OKAY / Finished
fastboot reboot
```

> If `fastboot devices` shows nothing: try another cable/port; install platform-tools (macOS); check udev rules/permissions (Linux).

### 6. Flashing — Method B: on-device `dd` (no fastboot needed)

From a booted Debian root shell:

```sh
# Double-check that boot is /dev/sde40 (PARTNAME=boot, 64 MB)
dd if=/boot-full-20261217.img of=/dev/sde40 bs=4096 conv=fsync
sync
reboot
```

> Touch ONLY the boot partition. Run `sync` before rebooting.

### 7. First boot & enabling the 2.09 GHz Gold cluster

After reboot you are in a **clean boot state**: OSM stays disabled and Gold runs at about **307 MHz** by default — this is expected, not a failure.

```sh
# 1) Confirm the new kernel
uname -r                         # 7.3.5
cat /sys/devices/system/cpu/cpu4/cpu_capacity   # 1024
cat /sys/devices/system/cpu/cpu0/cpu_capacity   # 682

# 2) Install and load the tuning module (prebuilt/goldclk.ko matches this kernel)
cp goldclk.ko /usr/local/lib/osm/goldclk.ko
chmod 644 /usr/local/lib/osm/goldclk.ko
insmod /usr/local/lib/osm/goldclk.ko idx=24     # 2092.8 MHz / 1050 mV

# 3) Verify
dmesg | grep goldclk
# expect: goldclk: start idx=24 mv=1050 rcg=0x500
#         goldclk: CPRh mv=1050 step=174 ctl=0x9a200b1 ...
#         goldclk: done RCG CMD=0x2 CFG=0x500 | PLL MODE=0x7 L=0x6d USER=0x9 STAT=0x10000
```

- Profiles: `idx=15` → 1401.6 MHz / 900 mV (conservative); `idx=20` → 1785.6 MHz / 983 mV; `idx=24` → 2092.8 MHz / 1050 mV.
- Change profile: `rmmod goldclk && insmod /usr/local/lib/osm/goldclk.ko idx=20`.
- Auto-load at boot (optional systemd):

```ini
# /etc/systemd/system/osm-gold.service
[Unit]
Description=Set gold cluster frequency (goldclk)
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

> If an old `osm-gold.service` already exists, update its path/arguments to `goldclk.ko idx=24`.
> Note: mainline has no cpufreq driver, so there is no `scaling_cur_freq`; verify via `dmesg` and actual throughput.

### 8. Rollback / recovery

- **Disable tuning only**: `rmmod goldclk` leaves hardware state as-is; **rebooting** restores the boot default (~307 MHz). If you enabled `osm-gold.service`, disable it first: `systemctl disable --now osm-gold.service`.
- **Kernel rollback**: flash your backup back:
  ```sh
  fastboot flash boot boot-backup.img && fastboot reboot
  # or on-device dd
  dd if=/root/boot-backup.img of=/dev/sde40 bs=4096 conv=fsync && sync && reboot
  ```
- **Hung / black screen**: hold Power for 10–15 s to force reset; try fastboot and restore the backup/original boot image. If still dead, use the model's official recovery path (EDL/9008 etc., out of scope here).

### 9. Troubleshooting

| Symptom | Action |
|---|---|
| `fastboot devices` prints nothing | Change cable/port; check platform-tools/drivers; check udev permissions (Linux); re-enter fastboot with keys |
| Black screen / no boot after flashing | Verify SHA256; confirm you wrote the boot partition; hold Power to reset; flash `boot-backup.img` back |
| `insmod: invalid module format` | Module/kernel mismatch: use the bundled `prebuilt/goldclk.ko`, or rebuild against your kernel tree |
| Gold stuck at ~307 MHz | Confirm `idx=24` loaded; make sure no service enabled OSM (`0x179c3004=1`) or wrote `perf_state`; check `dmesg | grep goldclk` for PLL `L` and `STAT=0x10000` |
| WiFi missing | Firmware is **not** included in the repo; ensure `/lib/firmware` on your rootfs has WCN3990 firmware; optionally update `/lib/modules/7.3.5` from `modules.tar.gz` (backup first) |
| Overheating / crashes | Immediately `rmmod goldclk` or reboot, and restore the backup boot image; do not run sustained 2.09 GHz load |

**Disclaimer reminder**: This guide is experimental and provided under GPL-2.0 "AS IS" with no warranty; follow [`DISCLAIMER.md`](DISCLAIMER.md) and proceed at your own risk.
