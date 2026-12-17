# sagit-gold-osm

**中文** | [English](README.en.md)

**Xiaomi Mi 6 (sagit / MSM8998) mainline Linux：OSM 关闭状态下直接设定 Gold 大核频率（最高实测 2092.8 MHz）**

实验性内核模块、完整内核构建配方与寄存器级调查记录。在单台小米6（上游 Linux 7.3.5 + Debian 13）上验证：
`goldclk.ko` 通过 CPRh 开环调压 + 直写 perfcl PLL `L_VAL` + 切 APCS RCG 源，
在 **OSM 保持 disabled** 的前提下把大核（cpu4-7）推到 2.09 GHz。

> ⚠️ **警告 / DISCLAIMER**
> - 这是实验性 PoC，不是稳定版驱动。仅在单台设备上做过短时（15s 满载）验证，**没有**长期稳定性/温升/老化测试。
> - 固定频率、**无 DVFS、无温控降频**，CPRh 开环电压 900–1050 mV，存在**挂死、过热、器件损坏**风险。
> - 仅面向已解锁 bootloader 并自行编译 mainline 内核的 sagit 设备主人；使用后果自负，不提供任何担保（见 `LICENSE`）。
> - 操作前请确认你能通过按键/看门狗/刷回原厂 boot 分区恢复设备。
> - 完整免责声明（中英双语）：[`DISCLAIMER.md`](DISCLAIMER.md)；完整刷机教程（中英双语）：[`FLASHING.md`](FLASHING.md)。

---

## ⚡ 预编译成品（免编译，直接下载）

不想自己编译？仓库 [`prebuilt/`](prebuilt/) 已放好本次完整编译的全部成品（并发布在 Releases）：

| 成品 | 文件 | 说明 |
|---|---|---|
| 可刷 boot 镜像 | [`prebuilt/boot-full-20261217.img`](prebuilt/boot-full-20261217.img) | 完整内核 Android boot 镜像，fastboot / dd 直刷 |
| 完整内核 | [`prebuilt/Image.gz-dtb`](prebuilt/Image.gz-dtb) | Linux 7.3.5 完整内核（Image.gz + Mi 6 DTB，capacity 已修正） |
| 核心模块 | [`prebuilt/goldclk.ko`](prebuilt/goldclk.ko) | 大核调频（`insmod goldclk.ko idx=24` → 2092.8 MHz） |
| 探针模块 | `prebuilt/plltry.ko`、`prebuilt/osmfull.ko` | 寄存器实验用 |
| 全部内核模块 | [`prebuilt/modules.tar.gz`](prebuilt/modules.tar.gz) | 本次内核对应的 `lib/modules/7.3.5/` 完整模块 |
| 配置与校验 | `prebuilt/config-7.3.5`、`prebuilt/patch-report.txt`、`prebuilt/SHA256SUMS`、`prebuilt/build-info.txt` | 可复现构建 |

```sh
# 刷入完整内核（先备份原 boot 分区！）
fastboot flash boot prebuilt/boot-full-20261217.img && fastboot reboot
# 或设备内：dd if=prebuilt/boot-full-20261217.img of=/dev/sde40 bs=4096 conv=fsync && sync && reboot

# 开机后启用 2.09GHz 大核（默认约 307MHz）
insmod prebuilt/goldclk.ko idx=24
```

详细步骤、校验值和开机自启服务见 [`prebuilt/README.md`](prebuilt/README.md)，完整发布说明见 [`RELEASE_NOTES.md`](RELEASE_NOTES.md)。
校验：`cd prebuilt && shasum -a 256 -c SHA256SUMS`。

---

## 测试机配置

| 项目 | 配置 |
|---|---|
| 设备 | Xiaomi Mi 6（代号 **sagit**） |
| SoC / GPU | Qualcomm Snapdragon 835（**MSM8998**）：4× Kryo 280 Gold + 4× Kryo 280 Silver；Adreno 540 |
| 内存 / 存储 | 6 GB LPDDR4X / 128 GB UFS 2.1 |
| 分区 | rootfs `/dev/sda17`（ext4，约 112 GiB）；**boot `/dev/sde40`**（64 MB，`PARTNAME=boot`） |
| 屏幕 | 5.15 英寸 1920×1080 |
| 系统 / 内核 | **Debian 13 (Trixie) arm64**；上游 **Linux 7.3.5** + 本仓库 DTS/配置/补丁（`prebuilt/config-7.3.5`） |
| 引导 | bootloader 已解锁；boot 分区用设备内 `dd` 刷入（fastboot 通道亦验证） |
| 频率 | 默认 OSM disabled：Gold ~307 MHz、Silver ~1545–1552 MHz；`goldclk.ko idx=24` 后 Gold **2092.8 MHz @ 1050 mV** |
| 调度容量 | DTB 修正 `1536` 后：Silver 1024 / Gold 682 |
| 实测 | Gold 415.6–418.0 MIT/s，Silver 308.3 MIT/s；15 s 满载 34.9 °C；8 核在线；仅短时验证 |

> `prebuilt/boot-full-20261217.img` 的 cmdline 为 `root=/dev/sda17`、ramdisk 为空，**仅适用于上面这套 Debian 13 根文件系统布局**；
> Android/MIUI 或其他分区布局请勿直刷，可基于你自己的 boot.img 用 `scripts/replace_kernel.py` 重新打包。

## 刷机教程（完整版：[`FLASHING.md`](FLASHING.md)，中英双语）

> ⚠️ 刷机前先读 [`DISCLAIMER.md`](DISCLAIMER.md)。高风险管理操作：**先备份当前 boot 分区**，确认能通过 fastboot/按键恢复。

1. **下载并校验**：`prebuilt/boot-full-20261217.img`（SHA256 必须等于 `e6d5903d8795556413c793802fdd4da90431d4181fc50f2ea434b274c3d27cd0`）。
2. **备份 boot 分区**（root shell，先确认 `PARTNAME=boot` 是哪个设备）：
   ```sh
   for b in /sys/class/block/sd*; do n=$(basename $b); p=$(grep PARTNAME $b/uevent | cut -d= -f2); echo "$n $p"; done
   dd if=/dev/sde40 of=/root/boot-backup.img bs=4096 conv=fsync && sync
   ```
3. **刷入（任选其一）**：
   - **fastboot（推荐）**：关机后按住 **音量下 + 电源** 进 fastboot；`fastboot devices` 确认连接；`fastboot flash boot boot-full-20261217.img`；`fastboot reboot`。
   - **设备内 dd**：`dd if=boot-full-20261217.img of=/dev/sde40 bs=4096 conv=fsync && sync && reboot`（分区号必须确认为 boot，写错会变砖）。
4. **首次启动**：干净开机态 OSM disabled，Gold 默认约 **307 MHz**（正常）。验证 `uname -r` = 7.3.5，`cpu4/cpu_capacity` = 1024，`cpu0/cpu_capacity` = 682。
5. **开启 2.09 GHz 大核**：
   ```sh
   cp goldclk.ko /usr/local/lib/osm/goldclk.ko && chmod 644 /usr/local/lib/osm/goldclk.ko
   insmod /usr/local/lib/osm/goldclk.ko idx=24
   dmesg | grep goldclk
   ```
   开机自启的 systemd 服务示例见 `FLASHING.md` / `prebuilt/README.md`。
6. **回滚**：`fastboot flash boot boot-backup.img`（或 `dd` 写回备份）；仅关大核：`rmmod goldclk` 后重启回 ~307 MHz。
7. **故障排查**（fastboot 不识、黑屏、模块格式错误、WiFi 缺失、过热处理）见 `FLASHING.md` 表格。

---

## 它解决什么问题

mainline 下 MSM8998 没有可用的 cpufreq 驱动，且这台机器引导器**没有初始化 OSM**（sequencer 微码 RAM 与大多数参数槽还被 TZ 写保护）。
结果：Gold 簇停在 RCG = GPLL 的约 307 MHz，吞吐只有 Silver 簇的 1/5。

本仓库走的是"**不碰 OSM、不装微码**"的旁路：

1. **CPRh apc1（`0x179c4000`）开环调压**：先开 `gcc_hmss_rbcpr_clk`（GCC clk id 82），
   再给 26 个 corner 写目标电压：`step = (mV - 352) / 4`，`corner = step | step<<8 | BIT(29)`，`ctl = 0x9a200b1`。
2. **直写 perfcl PLL `L_VAL`**（`0x17816000 + 0x04`）：`MODE=0x7` 运行中直接生效，**不需要** 0→2→6→7 重锁。
   频率 = `L × 19.2 MHz`。
3. **切 APCS RCG 源**（`0x17811000`）：写 `CFG=0x500`（`SRC_SEL=5` PLL early，`hid_div=0`），
   再写 `CMD |= BIT(0)` 并轮询清零。

**关键：全程不要 enable OSM**（`0x179c3004=1`）。OSM 一旦接管，PLL `L_VAL` 写入就不再影响频率；
"600 MHz" 也只是 OSM 把 RCG 切到 GPLL0 的结果，并非真正在 PLL 上跑（详见 `docs/`）。

## 实测数据

设备：Xiaomi Mi 6 (sagit, MSM8998)，上游 Linux 7.3.5 + Debian 13 arm64。
吞吐使用自写整数基准（`mi6bench int`，与频率近似线性；614.4 MHz ≈ 122.4 MIT/s）。

| `idx` | `L_VAL` | 电压 | 频率 | 吞吐 | 备注 |
|---|---|---|---|---|---|
| — | `0x20` | — | ~307 MHz | 59.8 MIT/s | 开机原始态（RCG=GPLL/div） |
| 15 | `0x49` | 900 mV | 1401.6 MHz | 278.0 MIT/s | 稳 |
| 20 | `0x5d` | 983 mV | 1785.6 MHz | 354.4 MIT/s | 稳 |
| **24** | **`0x6d`** | **1050 mV** | **2092.8 MHz** | **415.6–418.0 MIT/s** | 模块默认最高档；15 s 满载 34.9 °C |

同时 Silver 簇不受影响（308.3 MIT/s），温度传感器 34–35 °C，8 核在线。

> 模块默认 `idx=15`（1.4 GHz / 900 mV）偏保守；要 2.09 GHz 需显式 `idx=24`。
> 不同体质/散热条件下结果可能不同，建议从低档逐步试。

## 前置条件

- 内核：upstream Linux 7.3.5+（有 `qcom_scm`、`gcc-msm8998`、APCS 时钟/复位支持），
  已能在 sagit 上启动并加载 out-of-tree 模块（有内核头/构建目录）。
- 干净开机态：**OSM 未被任何服务/模块 enable**（没有写 `0x179c3004=1`、没有写 `perf_state`）。
- 已解锁 bootloader，有 root，有可回滚的 boot 镜像。
- 若系统里没有 cpufreq 驱动（固定频率）：DT 的 `capacity-dmips-mhz` 应保持 gold=1536（不要用 198），
  否则调度器不会用大核。注意 198 是旧实验补丁，正常上游是 1536。

## 构建与使用

```sh
# 1) 编译（指向你的目标内核构建目录）
make -C /path/to/linux-7.3.5 M=$PWD modules

# 2) 加载（按需选档，建议先保守档）
sudo insmod goldclk.ko idx=15        # 1401.6 MHz / 900 mV
sudo insmod goldclk.ko idx=20        # 1785.6 MHz / 983 mV
sudo insmod goldclk.ko idx=24        # 2092.8 MHz / 1050 mV

# 3) 看日志
dmesg | grep goldclk
# goldclk: start idx=24 mv=1050 rcg=0x500
# goldclk: CPRh mv=1050 step=174 ctl=0x9a200b1 status=...
# goldclk: done RCG CMD=0x2 CFG=0x500 | PLL MODE=0x7 L=0x6d USER=0x9 STAT=0x10000

# 4) 换档：rmmod 后重新 insmod 其他 idx
sudo rmmod goldclk
sudo insmod goldclk.ko idx=20
```

`goldclk` 参数：

| 参数 | 默认 | 含义 |
|---|---|---|
| `idx` | `15` | 档位索引（`goldclk.c` 内置 25 档 LUT，包含频率/电压） |
| `mv` | `0` | 覆盖目标电压（mV），0=用 LUT 里的值 |
| `rcg` | `0x500` | APCS RCG `CFG` 值：`0x500`=PLL early 满速；`0x300`=PLL main（可能 ÷2，取决于 USER_CTL） |
| `docpr` | `1` | 是否执行 CPRh 开环调压 |
| `do_pll` | `1` | 是否写 PLL `L_VAL` |

**回滚/恢复**：`rmmod goldclk` 不会还原硬件状态（寄存器保持）。**整机重启**回到开机原始态（约 307 MHz）。
不会修改 flash / boot 分区。

## 注意事项（踩过的坑）

1. **不要 enable OSM 后再写 PLL**：`0x179c3004=1` 或写 `perf_state` 会让 RCG 切到 GPLL0（`CFG=0x400`，600 MHz）、
   `STAT` 掉锁，之后 `L_VAL` 写入不再生效。
2. **不要做 PLL `MODE 0→2→6→7` relock**，尤其是在 RCG 正挂在 PLL 上时——会把 CPU 时钟停掉导致整机挂死。
   本方案在 `MODE=7` 运行中直接改 `L_VAL` 即可。
3. **碰 CPRh 前必须先开 `gcc_hmss_rbcpr_clk`**，否则读 `0x179c4000` 会总线挂死。
4. **这不是 TrustZone 绕过**：恰恰相反，调查证实 TZ 保护了 sequencer 微码 RAM 和绝大多数参数槽
   （SCM 写也多数被丢弃，只有 8 个槽可写：15,31,32,57,58,72,76,88）。
5. 开机默认没有 OSM 初始化、没有 cpufreq；本模块只设 gold 簇，silver 由引导器固定在 ~1.5 GHz。
6. 不要用于未授权的他人设备；仅用于你自己的硬件研究与实验。

## 构建完整内核（可刷机）

本仓库同时带有**完整内核构建配方**（`kernel/` + `scripts/`），可从上游 Linux 7.3.5 完整编译出
能刷入 Mi 6 的内核镜像，不需要依赖别人预编译的文件（完整源码树由脚本下载，不存进 git）：

```sh
# 依赖：gcc make flex bison bc libssl-dev python3 xz gzip curl
sh scripts/build-kernel.sh
# 产物：$HOME/kbuild/sagit-gold-osm-build/Image.gz-dtb  (完整内核: Image.gz + sagit DTB)
#       $HOME/kbuild/sagit-gold-osm-build/modules.tar.gz
#       $HOME/kbuild/sagit-gold-osm-build/patch-report.txt

# 用你现有的可启动 boot.img 作为模板换内核（保留 header/cmdline/ramdisk）
python3 scripts/replace_kernel.py base-boot.img \
    $HOME/kbuild/sagit-gold-osm-build/Image.gz-dtb boot-new.img

# fastboot 刷入（或 dd 到 boot 分区，见 kernel/README.md）
fastboot flash boot boot-new.img
```

说明：
- 脚本从清华 TUNA / kernel.org 下载 `linux-7.3.5.tar.xz`，放入 `kernel/dts/`、`kernel/configs/`，
  打 `kernel/patches/` 补丁后编译 `Image dtbs modules`，把 `Image.gz` 与 `msm8998-xiaomi-sagit.dtb` 拼成 `Image.gz-dtb`。
- **完整内核源码不入库**（160 MB 源码包），请按 GPL-2.0 从 kernel.org 获取上游 7.3.5 源码 + 本仓库补丁。
- 换内核后，out-of-tree 模块（`goldclk.ko` 等）要对着新内核重新 `make -C <新内核源码树> M=$PWD modules` 再加载。
- 详细步骤与风险提示见 [`kernel/README.md`](kernel/README.md)。

## 仓库内容

| 文件 | 说明 |
|---|---|
| `goldclk.c` | **推荐模块**：CPRh 开环调压 + PLL `L_VAL` + RCG 切源（OSM 保持关闭） |
| `plltry.c` | 底层探针：单独读写 PLL、CPRh、RCG 的调试模块（含 `rcgsel`/`seq`/`setcpr` 等参数，部分操作有挂死风险） |
| `osmfull.c` | OSM 完整序列/寄存器探测模块（mode 0–13，研究用；部分 mode 会挂死或需要重启，慎用） |
| `kernel/` | 完整内核构建配方：sagit DTS、defconfig、`mi6.fragment`、设备驱动补丁、构建说明 |
| `scripts/build-kernel.sh` | 下载上游 7.3.5 + 打补丁 → 编出 `Image.gz-dtb` 与 `modules.tar.gz` |
| `scripts/replace_kernel.py` | 用现有 boot.img 模板替换内核，生成可刷 `boot*.img` |
| `Makefile` | 编译三个 out-of-tree 模块（需指定目标内核树） |
| `docs/` | 寄存器级调查记录（先读 `docs/README.md`） |
| `NOTICE` | 第三方出处与致谢 |
| `prebuilt/` | 预编译成品：boot 镜像、完整内核、模块、配置、校验（见上） |
| `FLASHING.md` | **刷机教程（中英双语）**：测试机配置、备份、fastboot/dd、开启 2.09GHz、回滚、排错 |
| `DISCLAIMER.md` | **免责声明（中英双语）** |
| `README.en.md` | English README |
| `LICENSE` | GPL-2.0（全文） |

## 许可证

本项目代码以 **GPL-2.0-only** 发布，见 `LICENSE`。内核模块依赖 GPL 导出的内核符号，
必须与 Linux 内核的 GPL-2.0 许可兼容。第三方出处见 `NOTICE`。
