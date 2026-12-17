# sagit-gold-osm

**Xiaomi Mi 6 (sagit / MSM8998) mainline Linux: direct Gold-cluster frequency control with OSM disabled (up to 2092.8 MHz measured)**

Experimental kernel modules, a complete kernel build recipe and register-level research notes.
Validated on a single Xiaomi Mi 6 running upstream Linux 7.3.5 + Debian 13:
`goldclk.ko` programs CPRh open-loop voltage, writes the perfcl PLL `L_VAL` directly and switches the APCS RCG source,
pushing the Gold cluster (cpu4-7) to 2.09 GHz while **OSM stays disabled**.

> ⚠️ **WARNING / DISCLAIMER** (full bilingual text: [`DISCLAIMER.md`](DISCLAIMER.md))
> - Experimental PoC, not a stable driver. Short validation only (15 s full load) on one device; **no** long-term stability/thermal/aging testing.
> - Fixed frequency, **no DVFS, no thermal throttling**, CPRh open-loop 900–1050 mV. Risk of **hangs, overheating, hardware damage**.
> - For unlocked-bootloader sagit owners running a mainline kernel; use at your own risk, no warranty (see `LICENSE`).
> - Make sure you can recover via hardware keys / watchdog / flashing back a boot image **before** proceeding.
> - Read the full flashing guide in [`FLASHING.md`](FLASHING.md) (bilingual) before flashing.

---

## ⚡ Prebuilt artifacts (no compilation needed)

Artifacts from the full build are in [`prebuilt/`](prebuilt/) and attached to Releases:

| Artifact | File | Notes |
|---|---|---|
| Flashable boot image | [`prebuilt/boot-full-20261217.img`](prebuilt/boot-full-20261217.img) | Complete kernel Android boot image; flash via fastboot or `dd` |
| Complete kernel | [`prebuilt/Image.gz-dtb`](prebuilt/Image.gz-dtb) | Linux 7.3.5 kernel (Image.gz + Mi 6 DTB, fixed capacities) |
| Core module | [`prebuilt/goldclk.ko`](prebuilt/goldclk.ko) | Gold tuning (`insmod goldclk.ko idx=24` → 2092.8 MHz) |
| Probe modules | `prebuilt/plltry.ko`, `prebuilt/osmfull.ko` | Research use only |
| All kernel modules | [`prebuilt/modules.tar.gz`](prebuilt/modules.tar.gz) | Full `lib/modules/7.3.5/` from this build |
| Config & checksums | `prebuilt/config-7.3.5`, `prebuilt/patch-report.txt`, `prebuilt/SHA256SUMS`, `prebuilt/build-info.txt` | Reproducibility |

```sh
# Flash the full kernel (BACK UP YOUR BOOT PARTITION FIRST!)
fastboot flash boot prebuilt/boot-full-20261217.img && fastboot reboot
# or on-device: dd if=prebuilt/boot-full-20261217.img of=/dev/sde40 bs=4096 conv=fsync && sync && reboot

# Enable 2.09 GHz Gold after boot (default is ~307 MHz)
insmod prebuilt/goldclk.ko idx=24
```

**Full flashing guide (device config, backup, fastboot, dd, systemd auto-load, rollback, troubleshooting): [`FLASHING.md`](FLASHING.md)** (Chinese + English).
Release notes: [`RELEASE_NOTES.md`](RELEASE_NOTES.md). Verify: `cd prebuilt && shasum -a 256 -c SHA256SUMS`.

> **Prebuilt boot image compatibility**: `boot-full-20261217.img` carries `root=/dev/sda17` in its cmdline and an empty ramdisk.
> It only targets this project's **Debian 13 arm64 rootfs layout on `/dev/sda17`**. Do **not** flash it on Android/MIUI or other layouts —
> repack with `scripts/replace_kernel.py` using your own boot image as template instead.

---

## ⚙️ Tested device configuration

| Item | Value |
|---|---|
| Device | Xiaomi Mi 6 (codename **sagit**) |
| SoC | Qualcomm Snapdragon 835 (**MSM8998**): 4× Kryo 280 Gold + 4× Kryo 280 Silver |
| GPU | Adreno 540 |
| RAM / Storage | 6 GB LPDDR4X; 128 GB UFS 2.1 |
| Partitions | rootfs `/dev/sda17` (ext4, ~112 GiB); **boot `/dev/sde40`** (64 MB, `PARTNAME=boot`) |
| Display | 5.15-inch 1920×1080 |
| OS / Kernel | Debian 13 (Trixie) arm64; upstream **Linux 7.3.5** + repo DTS/defconfig/fragment/patches (`prebuilt/config-7.3.5`) |
| Bootloader | Unlocked; boot partition flashed via `dd` (fastboot path also validated) |
| Network | USB NCM gadget + WCN3990 WiFi (firmware in rootfs, not in repo) |
| Default clocks | OSM disabled: Gold ~307 MHz, Silver ~1545–1552 MHz |
| With `goldclk.ko` | Gold **2092.8 MHz @ 1050 mV** (idx 24); Silver unchanged |
| Scheduler capacity | Silver 1024 / Gold 682 (after DTB `capacity-dmips-mhz = 1536` fix) |
| Measured | Gold 415.6–418.0 MIT/s, Silver 308.3 MIT/s; 15 s Gold full load 34.9 °C; 8 cores online; 0 WiFi firmware crashes |

See [`FLASHING.md`](FLASHING.md) for the full flashing walkthrough in both languages.

## What problem it solves

Mainline Linux has no usable cpufreq driver for MSM8998, and this bootloader **does not initialize the OSM**
(the sequencer microcode RAM and most parameter slots are also write-protected by TrustZone).
As a result, the Gold cluster stays on GPLL via the RCG at about 307 MHz — roughly one fifth of the Silver cluster's throughput.

This project takes a bypass that **never touches OSM or loads microcode**:

1. **CPRh apc1 (`0x179c4000`) open-loop voltage**: first enable `gcc_hmss_rbcpr_clk` (GCC clk id 82),
   then program all 26 corners: `step = (mV - 352) / 4`, `corner = step | step<<8 | BIT(29)`, `ctl = 0x9a200b1`.
2. **Direct perfcl PLL `L_VAL` write** (`0x17816000 + 0x04`): effective immediately in `MODE=0x7`, **no** 0→2→6→7 relock needed.
   Frequency = `L × 19.2 MHz`.
3. **Switch the APCS RCG source** (`0x17811000`): write `CFG=0x500` (`SRC_SEL=5` PLL early, `hid_div=0`), then `CMD |= BIT(0)` and poll clear.

**Key: never enable OSM (`0x179c3004=1`).** Once OSM takes over, writing `L_VAL` no longer affects frequency;
the "600 MHz" state is just OSM switching the RCG to GPLL0, not running from the PLL (see `docs/`).

## Measured data

Device: Xiaomi Mi 6 (sagit, MSM8998), upstream Linux 7.3.5 + Debian 13 arm64.
Throughput via our integer benchmark (`mi6bench int`, roughly linear with frequency; 614.4 MHz ≈ 122.4 MIT/s).

| `idx` | `L_VAL` | Voltage | Frequency | Throughput | Notes |
|---|---|---|---|---|---|
| — | `0x20` | — | ~307 MHz | 59.8 MIT/s | Stock boot state (RCG = GPLL/div) |
| 15 | `0x49` | 900 mV | 1401.6 MHz | 278.0 MIT/s | stable |
| 20 | `0x5d` | 983 mV | 1785.6 MHz | 354.4 MIT/s | stable |
| **24** | **`0x6d`** | **1050 mV** | **2092.8 MHz** | **415.6–418.0 MIT/s** | max profile; 15 s full load 34.9 °C |

Silver cluster is unaffected (308.3 MIT/s), temperature 34–35 °C, 8 cores online.

> Module default is the conservative `idx=15` (1.4 GHz / 900 mV); explicitly pass `idx=24` for 2.09 GHz.
> Results vary by silicon/thermal conditions; start from lower profiles.

## Prerequisites

- Kernel: upstream Linux 7.3.5+ (with `qcom_scm`, `gcc-msm8998`, APCS clock/reset support), booted on sagit with out-of-tree module loading support (kernel headers/build tree available).
- Clean boot state: **OSM not enabled by any service/module** (no write to `0x179c3004=1`, no `perf_state` write).
- Unlocked bootloader, root, and a working boot image to roll back to.
- If you have no cpufreq driver (fixed-frequency setup): DT `capacity-dmips-mhz` must remain `gold=1536` (not 198), otherwise the scheduler avoids the big cores.

## Build & use

```sh
# 1) Build against your target kernel tree
make -C /path/to/linux-7.3.5 M=$PWD modules

# 2) Load (start with a conservative profile)
sudo insmod goldclk.ko idx=15        # 1401.6 MHz / 900 mV
sudo insmod goldclk.ko idx=20        # 1785.6 MHz / 983 mV
sudo insmod goldclk.ko idx=24        # 2092.8 MHz / 1050 mV

# 3) Check logs
dmesg | grep goldclk
# goldclk: start idx=24 mv=1050 rcg=0x500
# goldclk: CPRh mv=1050 step=174 ctl=0x9a200b1 status=...
# goldclk: done RCG CMD=0x2 CFG=0x500 | PLL MODE=0x7 L=0x6d USER=0x9 STAT=0x10000

# 4) Change profile: rmmod then insmod another idx
sudo rmmod goldclk
sudo insmod goldclk.ko idx=20
```

`goldclk` parameters:

| Param | Default | Meaning |
|---|---|---|
| `idx` | `15` | Profile index (25-entry LUT in `goldclk.c`) |
| `mv` | `0` | Override voltage (mV); 0 = use LUT value |
| `rcg` | `0x500` | APCS RCG `CFG`: `0x500` = PLL early full rate; `0x300` = PLL main (may be ÷2 depending on USER_CTL) |
| `docpr` | `1` | Program CPRh open-loop voltage |
| `do_pll` | `1` | Write PLL `L_VAL` |

**Rollback**: `rmmod goldclk` does not revert hardware state (registers persist); a **reboot** returns to the boot default (~307 MHz). No flash partition is modified by the module.

## Pitfalls (learned the hard way)

1. **Never write PLL after enabling OSM**: `0x179c3004=1` (or a `perf_state` write) switches the RCG to GPLL0 (`CFG=0x400`, 600 MHz) and drops PLL lock; subsequent `L_VAL` writes have no effect.
2. **Never do a PLL `MODE 0→2→6→7` relock**, especially while the RCG is sourced from the PLL — it stops the CPU clock and hangs the SoC. Just write `L_VAL` while `MODE=7`.
3. **Enable `gcc_hmss_rbcpr_clk` before touching CPRh**, otherwise reading `0x179c4000` hangs the bus.
4. **This is not a TrustZone bypass**: on the contrary, TZ protects the microcode RAM and most sequencer slots (most SCM writes are discarded; only slots 15,31,32,57,58,72,76,88 stick).
5. No OSM init and no cpufreq at boot; this module only tunes the Gold cluster; Silver stays at the bootloader rate (~1.5 GHz).
6. Do not use on devices you do not own; for your own hardware research only.

## Building the complete kernel (flashable)

The repo includes a **complete kernel build recipe** (`kernel/` + `scripts/`) that compiles a bootable Mi 6 kernel from upstream Linux 7.3.5 (the full source tarball is downloaded by the script and not stored in git):

```sh
# deps: gcc make flex bison bc libssl-dev python3 xz gzip curl
sh scripts/build-kernel.sh
# outputs: $HOME/kbuild/sagit-gold-osm-build/Image.gz-dtb  (complete kernel: Image.gz + sagit DTB)
#          $HOME/kbuild/sagit-gold-osm-build/modules.tar.gz
#          $HOME/kbuild/sagit-gold-osm-build/patch-report.txt

# Repack with your existing bootable boot.img (keeps header/cmdline/ramdisk)
python3 scripts/replace_kernel.py base-boot.img \
    $HOME/kbuild/sagit-gold-osm-build/Image.gz-dtb boot-new.img

fastboot flash boot boot-new.img
```

- The script fetches `linux-7.3.5.tar.xz` from TUNA/kernel.org, installs `kernel/dts/` + `kernel/configs/`, applies `kernel/patches/`, builds `Image dtbs modules`, and concatenates `Image.gz` + `msm8998-xiaomi-sagit.dtb` into `Image.gz-dtb`.
- Full source is not vendored (160 MB tarball); per GPL-2.0 get upstream 7.3.5 from kernel.org and apply this repo's patches.
- Rebuild out-of-tree modules (`goldclk.ko`, etc.) against the new kernel before loading: `make -C <new tree> M=$PWD modules`.
- See [`kernel/README.md`](kernel/README.md) for details and risks.

## Repository contents

| File | Description |
|---|---|
| `goldclk.c` | **Main module**: CPRh open-loop voltage + PLL `L_VAL` + RCG source switch (OSM stays disabled) |
| `plltry.c` | Low-level probe: PLL/CPRh/RCG debug module (some operations can hang the device) |
| `osmfull.c` | OSM sequencer/register probe (modes 0–13; research only, some modes hang/reboot) |
| `kernel/` | Complete kernel build recipe: sagit DTS, defconfig, `mi6.fragment`, device patches, build docs |
| `scripts/build-kernel.sh` | Fetch upstream 7.3.5 + patches → build `Image.gz-dtb` and `modules.tar.gz` |
| `scripts/replace_kernel.py` | Repack a new kernel into an existing boot.img template |
| `prebuilt/` | Prebuilt boot image, kernel image, modules, config, checksums, usage guide |
| `FLASHING.md` | **Bilingual flashing guide** (device config, backup, fastboot/dd, enable 2.09 GHz, rollback, troubleshooting) |
| `DISCLAIMER.md` | **Bilingual disclaimer** |
| `Makefile` | Build the three out-of-tree modules against a target kernel tree |
| `docs/` | Register-level investigation notes (start with `docs/README.md`) |
| `NOTICE` / `LICENSE` | Third-party attribution / GPL-2.0 full text |

## License

Code is released under **GPL-2.0-only**, see `LICENSE`. Kernel modules depend on GPL-exported kernel symbols and must remain GPL-2.0 compatible. Third-party attribution is in `NOTICE`.
