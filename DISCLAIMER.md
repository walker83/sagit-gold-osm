# 免责声明 / Disclaimer

## 中文

1. **实验性质**：本仓库中的内核、模块、预编译镜像与文档均为个人硬件研究与实验性 PoC（概念验证），**不是**稳定版驱动，也**不是**面向普通用户的刷机产品。
2. **无担保**：本项目按 **GPL-2.0-only** 许可“按现状”（AS IS）提供，不附带任何明示或默示的担保，包括但不限于适销性、特定用途适用性、无侵权、稳定运行、数据不丢失等保证（详见 `LICENSE`）。
3. **风险自担**：刷机、改内核、超频/定频、开环调压均可能导致**设备挂死、无法开机、变砖、数据丢失、电池/SoC/供电模块过热或永久损坏、保修失效**等后果。**一切风险与后果由使用者自行承担**，作者不对任何直接或间接损失负责。
4. **超频与散热风险**：本方案将 Gold 大核固定在最高 **2092.8 MHz / 1050 mV**，**没有 DVFS 动态调频、没有温控降频保护**，CPRh 电压为开环设定；仅做过短时（15 秒满载）验证，**长期稳定性、发热、老化均未评估**。若出现异常发热、死机、重启，请立即断电并刷回备份/原厂 boot。
5. **使用前提**：仅适用于**你本人拥有**、已解锁 bootloader、已备份原 boot 分区、并确认能够通过 fastboot/按键恢复的设备（测试对象为小米6 sagit + 本项目 Debian 13 rootfs 布局）。不要在未授权设备、生产设备或重要数据设备上尝试。刷入前请阅读 [`FLASHING.md`](FLASHING.md)。
6. **无关联**：本项目为个人独立项目，与小米（Xiaomi）、高通（Qualcomm）、Linux 基金会等**没有任何关联、赞助或背书关系**；所有商标归其各自所有者。
7. **合规**：使用者应自行确保其行为符合当地法律法规；不得将本项目用于任何未授权访问、侵权或非法用途。
8. **第三方内容**：仓库中不包含任何专有固件或厂商闭源二进制；第三方出处见 `NOTICE`。部分设备功能（WiFi/蓝牙/摄像头等）仍需使用者自行从合法来源获取相应固件到自己的 rootfs。
9. **继续使用或下载、刷入本项目任何产物，即视为你已阅读、理解并同意本免责声明的全部内容。** 如不同意，请立即停止使用并删除相关文件。

## English

1. **Experimental only**: The kernels, modules, prebuilt images and documentation in this repository are personal hardware-research experiments and a proof of concept (PoC). They are **not** a stable driver and **not** a consumer-ready flashing product.
2. **No warranty**: This project is provided "AS IS" under **GPL-2.0-only**, without any express or implied warranty, including but not limited to merchantability, fitness for a particular purpose, non-infringement, stability, or data preservation (see `LICENSE`).
3. **Use at your own risk**: Flashing, kernel replacement, overclocking/fixed-frequency operation and open-loop voltage control may cause **hangs, failure to boot, a bricked device, data loss, overheating or permanent damage to the battery/SoC/power rails, and voided warranty**. **You assume all risk and responsibility**; the authors are not liable for any direct or indirect damages.
4. **Overclocking & thermal risk**: This setup fixes the Gold cluster at up to **2092.8 MHz / 1050 mV** with **no DVFS and no thermal throttling**, using open-loop CPRh voltage. Only short (15-second full-load) validation was performed; **long-term stability, heat and aging have NOT been evaluated**. If the device overheats, hangs or reboots unexpectedly, power it off immediately and restore your backup/original boot image.
5. **Prerequisites**: For **your own device only**, with an unlocked bootloader, a backed-up boot partition, and a verified recovery path via fastboot/hardware keys (tested on Xiaomi Mi 6 sagit with this project's Debian 13 rootfs layout). Do not try it on unauthorized, production, or data-critical devices. Read [`FLASHING.md`](FLASHING.md) first.
6. **No affiliation**: This is an independent personal project, not affiliated with, sponsored by, or endorsed by Xiaomi, Qualcomm, the Linux Foundation, or any other party. All trademarks belong to their respective owners.
7. **Compliance**: You are responsible for ensuring your use complies with applicable laws. Do not use this project for unauthorized access, infringement, or any unlawful purpose.
8. **Third-party content**: No proprietary firmware or vendor closed-source binaries are redistributed here; see `NOTICE`. Some device functions (WiFi/Bluetooth/camera, etc.) still require you to obtain the relevant firmware from lawful sources for your own rootfs.
9. **By downloading, using or flashing any artifact from this project, you acknowledge that you have read, understood and accepted this entire disclaimer.** If you do not agree, stop using the project and delete the files immediately.
