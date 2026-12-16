# 小米6 大核调频 · 最终寄存器级结论（2026-12-14）

> **历史记录（已部分作废）**：后续 2026-12-15 的发现推翻了本文部分结论，请以 `notes-20261215-osm-disabled-direct-pll.md` 为准。

## 一句话

**gold 簇已从 307MHz 解锁到 ~600MHz（吞吐 59.7→119.7 MIT/s，整整 2 倍），
剩余的 2.09GHz 卡在 OSM 微码 RAM：它对 normal world 的 SCM 和 MMIO 两个通道
都写不进去，而 XBL 开机又从未装载这段微码——这是小米6 bootloader 的既成事实。**

## 结论演进（三轮迭代，每轮都有实测推翻上一轮）

| 轮次 | 假设 | 判决 | 证据 |
|---|---|---|---|
| 1 | TZ 影子寄存器拦截 OSM | ❌ 错 | 社区 8998 补丁明说 bootloader 不初始化 OSM/CPRh；mode=0 SCM 读与 MMIO 读完全一致 |
| 2 | 缺完整 enable 序列 | ✅ 对了一半 | 补齐 Sequencer/cycle counter/ACD 后 gold 59.7→119.7，PLL L 值真的下发了（0x5d=row20） |
| 3 | 缺 CPRh 电压闭环 | ❌ 电压不是瓶颈 | CPRh 从未被 boot 编程（ctl=0），但补上 1112mV 全钉开环 + OSM_ENABLED=1 后仍不切档 |
| 4 | 缺 OSM 微码装载 | ✅ 根因确认 | 微码 RAM 实测全 0；原厂 `osm-no-tz` 分支有现成数组；但**写不进去**（见下） |

## 高通 TZ 窗口权限矩阵（本机实测，本文档核心资产）

OSM 物理块 `0x179c0000-0x179c3fff`，按 4K 窗口划权限，**两个世界通道的能力互补**：

| 区域 | 物理地址 | MMIO（ioremap） | SCM（qcom_scm_io_*） |
|---|---|---|---|
| LUT 数据区 | fd + 0x150.. | **可写**（回读一致） | 未见必要 |
| Sequencer 参数槽 | fd + 0x1500 (=`0x179c2300` 窗口) | **写被静默丢弃** | **可写、可读** ✅ |
| 微码 instr RAM | fd + 0x500 (=`0x179c2500`) | 读回全 0，写无效 | **读 0、写 0** ❌ |
| 微码 branch RAM | fd + 0x170 (=`0x179c2170`) | 同上 | **同上** ❌ |
| perf domain 寄存器 | `0x179c3000` | 可读写 | 可读 |
| CPRh apc0/apc1 | `0x179c8000/0x179c4000` | **开 rbcpr 时钟后可读写**（门控下读=总线挂死） | 读回全 0 |
| PLL config | `0x17816000` 等 | **读/写 = SError 挂死** | 读 0 写失败 |

解读：高通的代理策略是**"FSM 参数表开放，FSM 程序本体封闭"**——OS 可以调
APM/mem-acc 的 crossover、LUT、电压表，但 Sequencer 微码 RAM 不在 SCM 白名单里。
Sequencer 参数槽"MMIO 假写成功 / SCM 真生效"双行为是 TZ 按窗口配置的典型指纹。

## 微码来源备忘（若未来 TZ 策略被突破可直接复用）

来自小米开源 `sagit-o-oss` 的 `drivers/clk/qcom/clk-cpu-osm.c`：
- `seq_instr[]` 150 words（首值 `0xc2005000`），装载 `SEQ_MEM_ADDR=0x500`
- `seq_br_instr[]` 47 words（首值 `0x248`），装载 `SEQ_CFG_BR_ADDR=0x170`
- 已完整抄录在 `ports/osmfull/osmfull.c` 的 mode=12/13 块中
- 地址槽值（perfcl）：l_val=`0x17816004` user_ctl=`0x1781600c` cfg_rcgr=`0x17811054`
  cmd_rcgr=`0x17811050` apm_ctl=`0x179d0010` apm_sts=`0x179d0018` itm=`0x179d143c`
  MIN_LVAL=43 POST_DIV1=0x1F POST_DIV2=0x11F GPLL_SEL=0x400 EARLY=0x500 MAIN=0x300

## 性能账（LCG 差分基线，2.02 op/cycle）

| 状态 | cpu4 吞吐 | 推算频率 |
|---|---|---|
| 出厂（boot，OSM 空转） | 59.7 MIT/s | ~307MHz ✅ 与 PLL L=0x20 吻合 |
| mode=3/8/13 重编程后 | **119.7 MIT/s** | ~600MHz（gold 已跟随 LUT 低档） |
| 理论满速（LUT row24） | 未达成 | 2092.8MHz 需微码 FSM |

cpu0（silver）恒为 ~1551MHz，不受影响。capacity 补丁（gold 198）继续有效，
调度器不会把单线程任务扔给大核。

## 剩余路线评估

1. **刷带微码装载的 XBL/ABL**——原厂 MIUI 的 OSM 编程发生在 TZ 侧（XBL 调
   `qcom_scm` OSM init SMC），Linux 拿不到也不该拿这块 RAM。除非拿到 8998 的
   工程签名 TZ，否则无解。不推荐。
2. **clk-cpu-osm-legacy 路线**——同样终结论为死路：该驱动的 set_rate 最终也是
   写 `perf_state` 请求 OSM FSM 干活，FSM 没微码一样不动；且它直接编程 PLL
   config 区的路径在本机 = SError 挂死。
3. **接受现状 / boot 时自动重编程**（推荐）——mode=3 序列可把 gold 从出厂 ~307MHz
   推到 ~600MHz（吞吐翻倍），稳定无副作用，但重启后 bootloader 恢复默认、需要重新编程。
   若要常态化，可把 mode=3 逻辑做成开机 systemd 自动 insmod 的模块。
   真正的性能大头（单线程 1551MHz 的 silver）一直完好。

## 操作安全备忘（血泪总结）

- CPRh 区读写前**必须**先开 `gcc_hmss_rbcpr_clk`（GCC 时钟 #82），门控下读 = 总线死
- PLL config 区（0x178/0x179_16000）对 Linux 完全封闭，摸 = 挂死
- Sequencer 参数槽：只认 SCM 写；MMIO 写会"成功"但无效（静默丢弃）
- 写 perf_state（0x1F10）后**绝不回读**该寄存器本身（曾致模块卡 Loading）
- 运行中反复 unbind/bind WCN3990 会触发 WiFi 固件崩溃循环，只能整机重启

## 文件索引

- 探测/编程模块：`ports/osmfull/osmfull.c`（mode 0-13，编译法见文件头注释）
- 早期探测：`ports/osmprobe/`、`ports/lutwrite/`
- 社区移植驱动：`ports/cpufreq-8998/final/`
- 原厂参考源码：`ports/cpufreq-8998/vendor-rom/clk-cpu-osm.c`
- capacity 补丁（已固化线上）：`project/patches/0010-*.patch`
