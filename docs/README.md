# 调查记录（按时间顺序）

本目录是小米6（sagit / MSM8998）大核（Gold, cpu4-7）调频问题的寄存器级调查记录。
结论在过程中被修正过，**请以最新一篇为准**：

1. `notes-20261213-register-level.md` — 早期寄存器级探测：确认 LUT/参数槽/CPRh 可直接写、OSM 未被引导器初始化。
2. `notes-20261214-microcode-ram-gate.md` — 当时认为"微码 RAM 是唯一闸门，2.09GHz 不可达"。**该结论已被 12-15 的发现推翻**（保留作过程记录）。
3. **`notes-20261215-osm-disabled-direct-pll.md` — 最终有效结论**：OSM 保持 disabled 时直接写 PLL `L_VAL` + 切 RCG 完全生效，2.09GHz 可达。

> 记录中的寄存器地址均针对 MSM8998 / Mi 6 (sagit)。不同设备/引导器版本可能不同，请自行验证。
> 内含部分高风险的寄存器操作，相关警告以最新一篇和根目录 `README.md` 为准。
