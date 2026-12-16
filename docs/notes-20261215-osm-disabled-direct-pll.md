# 小米6 大核调频：OSM 关闭态直写 PLL，2.09GHz 可达

日期：2026-12-15（2026-12-16 补充 capacity 修复）
平台：Xiaomi Mi 6（sagit，MSM8998），upstream Linux 7.3.5 + Debian 13 arm64

> 本文推翻更早"微码 RAM 是唯一闸门，2.09GHz 不刷 XBL/TZ 不可达"的结论。
> 之前所有 PLL `L_VAL` 写入测试失败，是因为开机服务/模块把 OSM enable 了；
> **OSM 启用后 `L_VAL` 不再受我们控制。OSM 保持 disabled 时，直写 `L_VAL` 完全生效。**

## 最终方案（3 步，全部在 OSM disabled 的干净开机态完成）

1. **调压（CPRh apc1，`0x179c4000`）**
   - 先经 `of_clk_get_from_provider()` 打开 `gcc_hmss_rbcpr_clk`（GCC clk id **82**），
     否则访问 `0x179c4000` 会总线挂死
   - 开环写 26 个 corner：`step = (mv*1000 - 352000) / 4000`；
     `corner = step | step<<8 | BIT(29)`；`ctl = 0x9a200b1`
     （`ctl` 位域：`(88<<1) | (4<<25) | (209<<17) | BIT(0)`）
2. **写 PLL `L_VAL`**（perfcl PLL `0x17816000 + 0x04`）
   - `MODE=0x7` 运行中直接生效，`STAT` 保持 `0x10000` locked
   - `L = freq_data & 0xff`（档位表来自 stock DT `qcom,perfcl-speedbin0-v0`，频率 = `L × 19.2 MHz`）
   - `USER_CTL=0x9`（引导器原值）、`CONFIG_CTL_LO=0x20000aa8` 保持不变
3. **APCS RCG 切源**（`0x17811000`）
   - 写 `CFG`（`+0x54`）= `0x500`（`SRC_SEL=5` PLL early、`hid_div=0` 不分频）
   - 再写 `CMD`（`+0x50`）`|= BIT(0)`，轮询 bit0 清零

**不要做**：
- PLL `MODE 0→2→6→7` relock —— 在 RCG 正挂在 PLL 上时做会把 CPU 时钟停掉 → 整机挂死（需看门狗/重启）
- **不要 enable OSM**（`ENABLE_REG = 0x179c3004` 写 1）—— 之后 PLL `L_VAL` 失效

## 实测数据

吞吐基准：`mi6bench int`（与频率近似线性；614.4 MHz ≈ 122.4 MIT/s）。

| LUT idx | L | 电压 | 频率 | 吞吐 | 备注 |
|---|---|---|---|---|---|
| 15 | `0x49` | 900 mV | 1401.6 MHz | 278.0 MIT/s | 稳 |
| 20 | `0x5d` | 983 mV | 1785.6 MHz | 354.4 MIT/s | 稳 |
| **24** | **`0x6d`** | **1050 mV** | **2092.8 MHz** | **415.6–418.0 MIT/s** | 15 s 满载 34.9 °C，稳 |
| — | `0x20` | — | 614.4 MHz | 122.4 MIT/s | 旧方案（OSM→GPLL0/614） |
| 开机原始态 | `0x20` | — | ~307 MHz（GPLL/div） | 59.8 MIT/s | RCG `CFG=0x403` |

同次测试 Silver（cpu0）308.3 MIT/s 不受影响；8 核在线；温度传感器 34–35 °C。
注意：仅短时测试，长期稳定性/温升未验证。

## 关键机制细节

### RCG 源选择（`0x17811054` CFG，`SRC_SEL = bits[10:8]`）
- `SRC=4` → GPLL0（约 600 MHz）
- `SRC=5` → PLL early（PLL 满速率，实测 614.4 MHz @ `L=0x20`，即 `L×19.2`）
- `SRC=3` → PLL main（可能 ÷2，取决于 `USER_CTL`）
- 引导器原值 `CFG=0x403`（SRC=4 且带分频）；OSM enable + 写 `perf_state` 后变 `0x400`（GPLL0 600 MHz）

### `USER_CTL` 的 ÷2 陷阱
- 开机原值 `USER_CTL=0x9`：`SRC=3` 路径无 ÷2（614.4 MHz），`SRC=5` 满速
- vendor 驱动里的 `USER_CTL=0x01000008`：`SRC=3` 路径变 ÷2（307.2 MHz）
- vendor 的 `CONFIG_CTL_LO=0x20004aa8` 与开机值 `0x20000aa8` 也不同，会门控 PLL 输出、导致 mux 切换失败
- 结论：**保留引导器的 `USER_CTL`/`CONFIG_CTL`，只改 `L_VAL`**

## 其他重要发现（副产物）

- OSM sequencer 参数槽只有 **15,31,32,57,58,72,76,88** 可经 SCM 写入；
  其余 additional_setup 槽（0,16,18,21,29,33,37…）与微码 RAM 被 TZ/XPU 屏蔽
  - MMIO 读恒 `0x70000`、写丢弃；SCM 写非授权槽返回成功但回读为 0
  - 微码 RAM（`@+0x500` 150 条 instr、`@+0x170` 47 条 br）读回全 0，SCM 写也被拒
- 引导器每次开机只写 4 个槽：`seq[57]=11, seq[58]=12, seq[72]=25, seq[76]=0x5b9`
- OSM enable + `perf_state` 写入会让 RCG→`0x400`（GPLL0 600 MHz）、PLL `STAT`→0，但 `L` 不变，FSM 未完成调频
- stock boot.img DT 没有 `qcom,osm-no-tz`；stock 内核二进制含 `osm-no-tz`/`lack of TZ` 字符串与微码数组，
  说明 stock 驱动支持该路径但 DT 未启用（原厂依赖 TZ 初始化）
- **这不是 TZ 绕过**：恰恰证明 TZ 对微码 RAM 和大部分 sequencer 槽有写保护，我们只是利用 OSM/CPRh 未被引导器初始化的现状

## capacity-dmips-mhz（2026-12-16 补充）

- 若沿用旧实验补丁把 gold 的 `capacity-dmips-mhz` 改成 198（当时大核只有 307/600 MHz 时的防变慢补丁），
  大核跑起来后调度器仍会避开大核。
- 恢复为原厂 **1536**（无 cpufreq、固定频率时）后：`cpu4 capacity=1024`，`cpu0 capacity=682`
  （silver 1024×1024/1536）。
- 上游 DT 原本就是 1536；只有打过本地 198 补丁的树需要改回来。

## 遗留/限制

- 固定频率，无 DVFS / 温控降频；可自选 `idx` 折中功耗温度
- 只适用于 sagit / MSM8998 + OSM disabled 的干净开机态
- 长期高负载发热与寿命影响未评估，实验性质，后果自负
