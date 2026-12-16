# 小米6 大核调频：寄存器级逆向与结论（2026-12-13 深夜）

> **历史记录（已部分作废）**：后续 2026-12-15 的发现推翻了本文部分结论，请以 `notes-20261215-osm-disabled-direct-pll.md` 为准。

> 本文记录通过**运行时内核模块**直接探测 MSM8998 的 APCS/OSM 寄存器，
> 最终定位大核锁 300 MHz 的真实原因，并给出哪些路能走、哪些不能走。

## 0. 一句话结论

**大核的 CPU PLL 被固定配置为 `L_VAL=0x20 / post_div=2 = 307.2 MHz`，
OSM 的 DCVS 从未被使能，LUT 从未被软件写入。**
这三件事里，LUT 可以补、OSM 使能位可以写，但**改 PLL 会让整机 hypervisor fault 重启**，
所以从 Linux 侧无法把大核拉到高频。原厂是靠 TZ（TrustZone）在开机时完成的。

## 1. 验证方法（重要，零风险）

设备内核无模块签名校验、无 MODVERSIONS、vermagic 是纯 `7.3.5`、支持 `CONFIG_MODULE_UNLOAD`，
所以可以**交叉编译 `.ko` 直接 insmod 做寄存器级实验**：

```bash
# 构建 VM 里（原生 aarch64，用空 CROSS_COMPILE）
make ARCH=arm64 CROSS_COMPILE= M=<dir> modules
# 设备上
insmod /tmp/xxx.ko param=val     # 失败重启即恢复，不碰 boot 分区
```

这套方法把"每次验证要刷机 25 分钟且可能变砖"降到了"insmod/rmmod 数秒"。
**以后所有硬件寄存器实验都应该先走这条路。**

## 2. 关键寄存器实测数据

### 2.1 APCS CPU PLL（决定性证据）

| 偏移 | 名称 | pwrcl（小核） | perfcl（大核） |
|---|---|---|---|
| `+0x00` | PLL_MODE | `0x7` | `0x7` |
| `+0x04` | **PLL_L_VAL** | **`0x51` = 81** | **`0x20` = 32** |
| `+0x0c` | PLL_USER_CTRL | `0x9` | `0x9` |
| `+0x10` | PLL_CONFIG_CTL | `0x20000aa8` | `0x20000aa8` |
| `+0x18` | — | `0x04000400` | `0x04000400` |
| `+0x2c` | PLL_STATUS | `0x00010000` | `0x00010000` |

- `+0x2c` 的 `BIT(16)` = `PLL_LOCK_DET_MASK`，**两簇都已锁定** → 硬件通路正常
- 基址：pwrcl `0x17916000`，perfcl `0x17816000`

频率反推（XO = 19.2 MHz）：

| 簇 | L_VAL | post_div | 计算值 | 实测值 |
|---|---|---|---|---|
| pwrcl | 81 | 1 | **1555.2 MHz** | 1551 MHz ✅ |
| perfcl | 32 | 2 | **307.2 MHz** | 298.5 MHz ✅ |

原厂表交叉验证：`L=109 → 2092.8 MHz`（`109 × 19.2 / 1`），证明**原厂 post_div = 1**。
所以大核被压住是**双因素**：L 值用了初始化默认 `0x20`，且 post_div 被设成 2。

### 2.2 OSM 寄存器块（`0x179c0000`，两簇各 0x2000）

| 区域 | 含义 | 实测 |
|---|---|---|
| `0x0000-0x0fff` | pwrcl sequencer 指令区 | 全 0 |
| `0x1000` fd0 | `+0x1024=1`（core ret map）、`+0x103c=0x1f8000`、`+0x1050=0x179d4020`、`+0x1070=0x05000000` | 13 个非零 |
| `0x1b00` fd0 | `+0x1b04=0x05dc00ff`、`+0x1b20=0x02408400`、`+0x1b30=0xf` | 少量非零 |
| `0x1f00` fd0 | **perf_state = `0x14` = 20** | 1 个非零 |
| `0x2000-0x2fff` | gold sequencer 指令区 | **全 0** |
| `0x3000` fd1 | 与 fd0 同构，`+0x3024=1` 等 | 14 个非零 |
| `0x3f00` fd1 | **perf_state = `0x14` = 20** | 1 个非零 |

**`REG_ENABLE`（fd0 `+0x1004` / fd1 `+0x3004`）读回都是 0** → OSM DCVS 未使能。

### 2.3 LUT 位置与格式（来自原厂驱动）

```c
#define INDEX_REG     0x1150    #define FREQ_REG     0x1154
#define VOLT_REG      0x1158    #define OVERRIDE_REG 0x115C
#define SPARE_REG     0x1164    #define OSM_REG_SIZE 32
```
gold 簇绝对地址 = `0x179c0000 + 0x2000 + 0x1150 = 0x179c3150`。
实测这些位置**读回全 0**（pwrcl 也读回 0），说明 LUT 是**只写影子寄存器**。

## 3. 做过的实验与结果

| # | 实验 | 写操作 | 结果 |
|---|---|---|---|
| 1 | 读 OSM 全块 | 无 | 两簇 perf_state=20，LUT 区读 0，ENABLE=0 |
| 2 | 读 APCS PLL | 无 | 两簇都锁定；大核 L_VAL=0x20 是小核的 1/2.5 |
| 3 | `fd1 perf_state <- 24` | 写 `0x179c3f10` | 系统存活，但**随后 readl 卡死**（模块卡在 Loading） |
| 4 | 重设 perfcl PLL（原厂序列 L=93） | 写 PLL 寄存器 | **hypervisor fault → 整机重启** ❌ |
| 5 | `fd1 ENABLE <- 1` | 写 `0x179c3004` | **安全，无崩溃**，但频率不变 |
| 6 | 写 gold LUT（25 档，原厂数据）+ `perf_state=20` | 写 `0x179c3150..` | 写成功、回读校验正确、**系统稳定**，但频率不变 |
| 7 | pwrcl `perf_state <- 5 / 0 / 22` | 写 `0x179c1f10` | 频率无稳定变化（1915/6640 是测量噪声） |

### 结论
- **写 PLL 寄存器 = 必崩**（实验 4）。因为 PLL 正在为运行中的核心供频，原厂重锁序列会先关输出，
  运行中就等于停核 → hypervisor 介入。原厂只在开机早期（核心还不在该 PLL 上）做这件事。
- **OSM 寄存器可写但不生效**（实验 5/6/7）。写入不报错、不崩溃，但硬件不采纳，
  说明 OSM 的真实控制权在 TZ 手里，Linux 侧的写入落在影子寄存器上。
- 这解释了一切矛盾：为什么"能写进去"却"频率不动"，为什么 LUT 读回全 0。

## 4. 原厂是怎么做到的（已从官方源码确认）

`MiCode/Xiaomi_Kernel_OpenSource` 分支 `sagit-o-oss`：

```
arch/arm/boot/dts/qcom/msm8998.dtsi
  qcom,cpu-clock-8998@179c0000
  compatible = "qcom,cpu-clock-osm-msm8998-v1"
  vdd-pwrcl-supply = <&apc0_pwrcl_vreg>;
  vdd-perfcl-supply = <&apc1_perfcl_vreg>;
  qcom,pwrcl-speedbin0-v0 = <22 档>   qcom,perfcl-speedbin0-v0 = <25 档>
```

关键点：
1. **原厂 DT 里没有 `qcom,osm-no-tz`** → 驱动中 `secure_init = false` → **依赖 TZ 初始化 OSM**
2. `clk_osm_setup_cluster_pll()` 只写 `L_VAL = 0x20` 作为**初始值**，之后靠 OSM 自己调
3. 运行时 `clk_osm_set_rate()` 只做一件事：`writel(index, base + 0x1F10)` —— 和实验 3/6 完全一样
4. 大核启动频率 `perfcl_boot_rate = 1747200000`（1.7472 GHz），小核 1.4016 GHz

**所以原厂能跑起来的前提是：TZ 在开机时把 OSM 完整编程（含 LUT + sequencer + PLL 配置）。
我们读不到、也改不动，因为 TZ 把这块的访问代理到了影子寄存器。**

## 5. 现在能做到的最好状态

`project/patches/0010-arm64-dts-qcom-msm8998-fix-gold-cluster-capacity.patch`
把 gold 簇 `capacity-dmips-mhz` 从 1536 改为 **198**（`1536 × 298.5 / 2361.6 ≈ 194`，取 198 留余量）。

| 指标 | 改前 | 改后 |
|---|---|---|
| 单线程落点 | 会飘到 300 MHz 大核 | **60/60 全部在 cpu0（1551 MHz）** |
| 8 核满载 | 8 核都用，调度器误判 | 8 核都用，慢核当填充核 |
| 总吞吐 | 1480 MIT/s | 1480 MIT/s（不降） |

不该禁核：`4×310 + 4×60 = 1480` > 只留小核 `4×310 = 1240`。

## 6. 剩余可能性（按可行性排序）

| 路线 | 说明 | 可行性 |
|---|---|---|
| TZ 侧配置 | 需改 `tz.img` 或找 TZ 的 OSM 配置入口 | 极低，无文档、签名校验 |
| 用原厂 `tz.img` + 我们内核 | 理论可行，但 TZ 与 SCM 接口版本强绑定，风险极高 | 低 |
| 下游内核 3.x/4.x 移植 | 就是把 sagit-o-oss 跑起来，再逐步回移驱动 | 中，但工作量大 |
| **接受 capacity 方案** | 已实现，稳定，单线程不再被坑 | ✅ 已完成 |

## 7. 归档产物

```
ports/
├── osmprobe/            # 只读/写入探测模块（可复用）
│   ├── osmprobe.c
│   └── Makefile
├── lutwrite/            # gold LUT 写入 + perf_state 切换模块
│   ├── lutwrite.c       # 内含原厂 25 档大核 LUT
│   └── Makefile
└── cpufreq-8998/
    ├── 原厂ROM-OSM逆向分析.md
    ├── gen_lut.py           # 从原厂 DT 生成 LUT 表
    └── vendor-rom/
        ├── clk-cpu-osm.c            # 原厂 OSM 驱动（97KB）
        ├── qcom-osm-binding.txt     # 官方 DT 绑定文档
        ├── msm8998.dtsi             # 含完整 speedbin 表
        ├── msm8998-regulator.dtsi   # CPRh + APC corner regulator
        └── sagit-msm8998-mtp.dtsi
```

## 8. 原厂大核 LUT 全表（25 档，供将来直接使用）

| idx | MHz | freq_data | override | spare | vc |
|---|---|---|---|---|---|
| 0 | 300.0 | 0x04000f | 0x1200020 | 1 | 1 |
| 1 | 345.6 | 0x05040012 | 0x2200020 | 1 | 2 |
| 2 | 422.4 | 0x05040016 | 0x2200020 | 1 | 3 |
| 3 | 480.0 | 0x05040019 | 0x2200020 | 1 | 4 |
| 4 | 556.8 | 0x0504001d | 0x3200020 | 1 | 5 |
| 5 | 633.6 | 0x05040021 | 0x3200020 | 1 | 6 |
| 6 | 710.4 | 0x05040025 | 0x3200020 | 1 | 7 |
| 7 | 787.2 | 0x05040029 | 0x4200020 | 1 | 8 |
| 8 | 844.8 | 0x0404002c | 0x4230023 | 1 | 9 |
| 9 | 902.4 | 0x0404002f | 0x4260026 | 1 | 10 |
| 10 | 979.2 | 0x04040033 | 0x5290029 | 1 | 11 |
| 11 | 1056.0 | 0x04040037 | 0x52c002c | 1 | 12 |
| 12 | 1171.2 | 0x0404003d | 0x6310031 | 2 | 13 |
| 13 | 1248.0 | 0x04040041 | 0x6340034 | 2 | 14 |
| 14 | 1324.8 | 0x04040045 | 0x6370037 | 2 | 15 |
| 15 | 1401.6 | 0x04040049 | 0x73a003a | 2 | 16 |
| 16 | 1478.4 | 0x0404004d | 0x73e003e | 2 | 17 |
| 17 | 1536.0 | 0x04040050 | 0x7400040 | 2 | 18 |
| 18 | 1632.0 | 0x04040055 | 0x8440044 | 2 | 19 |
| 19 | 1708.8 | 0x04040059 | 0x8470047 | 2 | 20 |
| 20 | 1785.6 | 0x0404005d | 0x94a004a | 2 | 21 |
| 21 | 1862.4 | 0x04040061 | 0x94e004e | 2 | 22 |
| 22 | 1939.2 | 0x04040065 | 0x9510051 | 3 | 23 |
| 23 | 2016.0 | 0x04040069 | 0xa540054 | 3 | 24 |
| 24 | 2092.8 | 0x0404006d | 0xa570057 | 3 | 25 |

小核（pwrcl）另有 22 档：300 → 1881.6 MHz，格式相同。

## 9. 安全提醒

- **绝对不要**在运行中写 APCS PLL（`0x17916000` / `0x17816000`）→ hypervisor fault 重启
- **不要** `readl` 回读 `perf_state`（`0x1f10`）→ 会挂死，模块卡在 Loading 且无法 rmmod
- 寄存器实验一律走 `insmod`，失败重启即恢复，不要 dd 写 boot 分区
- 打包 boot 镜像必须用 `scripts/replace_kernel.py`（保留原 header 的 cmdline），
  手工 `pack_bootimg.py` 漏 `root=/dev/sda17` 会导致内核 panic 无限重启
