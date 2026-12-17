# v0.1.0 — 小米6 大核 2.09GHz 预编译内核发布

首个**预编译成品**版本：不用自己编译，下载即可刷。

## 这是什么

Xiaomi Mi 6（sagit / MSM8998）上游主线 **Linux 7.3.5** 内核 + 大核（Gold, cpu4-7）调频模块。
不碰 OSM（不启用 sequencer/微码），通过 **CPRh 开环调压 + 直写 perfcl PLL `L_VAL` + 切 APCS RCG 源**，
把大核从开机默认约 307 MHz 推到 **2092.8 MHz**（实测 418 MIT/s，+~600%）。
同时修正了 DTB 的 `capacity-dmips-mhz`（Gold 1536 / Silver 1024），调度器 capacity 变为 1024/682。

## 下载成品（仓库 `prebuilt/`）

| 文件 | 说明 |
|---|---|
| `boot-full-20261217.img` | **可直接刷的 boot 镜像**（完整内核，建议首选） |
| `Image.gz-dtb` | 完整内核镜像（Image.gz + Mi 6 DTB），用于自行打包/研究 |
| `goldclk.ko` | 大核调频模块（`insmod goldclk.ko idx=24`） |
| `plltry.ko`、`osmfull.ko` | 寄存器探针模块（实验/研究） |
| `modules.tar.gz` | 本次内核对应的完整内核模块 |
| `config-7.3.5`、`patch-report.txt`、`SHA256SUMS` | 构建配置、补丁记录、校验值 |

## 实测数据

| 档位 `idx` | 频率 | 电压 | 吞吐 |
|---|---|---|---|
| 24 | 2092.8 MHz | 1050 mV | 415.6–418.0 MIT/s（15 s 满载 34.9°C） |
| 20 | 1785.6 MHz | 983 mV | 354.4 MIT/s |
| 15 | 1401.6 MHz | 900 mV | 278.0 MIT/s |
| 默认 | ~307 MHz | — | 59.8 MIT/s |

Silver 簇不受影响（308.3 MIT/s），8 核在线，WiFi 正常，温度 34–35°C。
（仅单台设备短时验证，长期稳定性未测。）

## 快速使用

```sh
# 1) 刷入完整内核（fastboot，推荐；刷前备份原 boot）
fastboot flash boot boot-full-20261217.img
fastboot reboot

# 2) 默认开机约 307MHz；上传并加载模块开大核
insmod goldclk.ko idx=24
# 或开机自动：写入 systemd 服务（见 prebuilt/README.md）

# 3) 回滚：重启回默认；或用备份 boot 镜像刷回
```

## 仓库内容

- `prebuilt/`：上述预编译成品 + 详细使用文档
- `goldclk.c` / `plltry.c` / `osmfull.c`：模块源码（GPL-2.0-only）
- `kernel/`：Mi 6 DTS、sagit_defconfig、mi6.fragment、设备驱动补丁（0001–0009）、构建说明
- `scripts/build-kernel.sh`、`scripts/replace_kernel.py`：一键从上游 Linux 7.3.5 编出 `Image.gz-dtb` 并打包 boot 镜像
- `docs/`：寄存器级调查记录（3 篇；以 12-15 结论为准）
- `LICENSE`（GPL-2.0）、`NOTICE`（第三方出处）

## 警告

- 实验性 PoC，固定频率、**无 DVFS、无温控降频**，开环电压 900–1050 mV
- 存在挂死、过热、器件老化/损坏风险；仅限自己的已解锁设备；使用后果自负
- 刷机前务必备份原 boot 分区并确认可恢复（fastboot / 按键）
- 这不是 TrustZone 绕过：OSM 与微码 RAM 仍受 TZ 保护，本方案只是 OSM 未启用状态下直接控 PLL/RCG

## 校验

所有二进制均可用 `prebuilt/SHA256SUMS` 校验；源码对应关系见 `prebuilt/build-info.txt` 与 `LICENSE`。
