# kernel/ — 完整内核构建配方（Linux 7.3.5 + Mi 6 sagit）

本目录不存放完整内核源码树（linux-7.3.5 源码包约 160 MB，直接从 kernel.org / 清华 TUNA 获取），
只放让上游 7.3.5 在小米6上正常跑起来所需的**设备树、配置和补丁**：

| 路径 | 说明 |
|---|---|
| `dts/msm8998-xiaomi-sagit.dts` | 小米6 设备树（基于上游 msm8998.dtsi，综合版） |
| `configs/sagit_defconfig` | 设备 defconfig |
| `configs/mi6.fragment` | Debian/容器/USB gadget 等配置片段，merge 到 defconfig 之上 |
| `patches/0001..0009*.patch` | 设备驱动补丁（ath10k、PMI8998 充电/电量计、camss、IMX386、mmcc、WLED、SMBX OTG 等；脚本会 dry-run，不适用则跳过） |

## 一键构建

```sh
# 依赖：gcc make flex bison bc libssl-dev python3 xz gzip curl（或在 arm64 机器上原生编译）
sh scripts/build-kernel.sh
```

脚本做的事情：下载/解包 `linux-7.3.5.tar.xz` → 放入 DTS/defconfig → 打补丁 → merge `mi6.fragment`
→ `make ARCH=arm64 Image dtbs modules` → 产出：

- `$BUILD_DIR/Image.gz-dtb`（完整内核，未压缩 DTB 拼在 gzip Image 后）
- `$BUILD_DIR/modules.tar.gz`（内核模块，含 `lib/modules/7.3.5/`）
- `$BUILD_DIR/config-7.3.5`、`$BUILD_DIR/patch-report.txt`

默认 `BUILD_DIR=$HOME/kbuild/sagit-gold-osm-build`；可用 `TARBALL=/path/to/linux-7.3.5.tar.xz` 跳过下载。

## 打成可刷的 boot.img

用已有能启动的 boot.img 作为模板（保留 header/cmdline/ramdisk，只换内核）：

```sh
python3 scripts/replace_kernel.py base-boot.img \
    $BUILD_DIR/Image.gz-dtb boot-new.img
```

`base-boot.img` 可以从设备 boot 分区导出，例如：

```sh
# 在手机上（root）查看 boot 分区名后 dd 导出；Mi 6 的 boot 分区通常是某个 sdX
dd if=/dev/sde40 of=/sdcard/boot-base.img bs=4096
```

刷入前务必备份原 boot 分区，并确认你能通过按键/fastboot 恢复。

## 刷机（高风险，见根目录 README 警告）

```sh
# 方式 A：fastboot（推荐，需进入 fastboot 模式）
fastboot flash boot boot-new.img && fastboot reboot

# 方式 B：在已启动的 Debian 里直接写 boot 分区（分区号以本机为准）
dd if=boot-new.img of=/dev/sde40 bs=4096 conv=fsync && sync && reboot
```

> - **不要**运行镜像/rootfs 重建类脚本去重装系统；只替换 boot 分区即可。
> - 新内核编译后，之前编译的 out-of-tree 模块（`goldclk.ko` 等）要**针对新内核重新编译**再使用：
>   `make -C $BUILD_DIR/linux-7.3.5 M=$PWD modules`
> - 没开 OSM 的干净开机态默认约 307 MHz；要用 2.09 GHz，重启后 `insmod goldclk.ko idx=24`（或做成开机服务）。
