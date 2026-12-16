#!/bin/sh
# Build a complete Linux 7.3.5 kernel for Xiaomi Mi 6 (sagit / MSM8998)
# from the upstream source tarball + the DTS/config/patches in this repo.
#
# Usage:   sh scripts/build-kernel.sh
# Env:
#   BUILD_DIR=/path   build directory (default: $HOME/kbuild/sagit-gold-osm-build)
#   TARBALL=/path     pre-downloaded linux-7.3.5.tar.xz (skips download)
#   JOBS=8            parallel make jobs
#
# Output:  $BUILD_DIR/Image.gz-dtb   (kernel Image.gz + sagit DTB, for boot.img)
#          $BUILD_DIR/modules.tar.gz (kernel modules under lib/)
#          $BUILD_DIR/patch-report.txt
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
TAG=linux-7.3.5
KDIR=${BUILD_DIR:-$HOME/kbuild/sagit-gold-osm-build}
TARBALL=${TARBALL:-$KDIR/$TAG.tar.xz}
JOBS=${JOBS:-$(nproc 2>/dev/null || echo 8)}

mkdir -p "$KDIR"

if [ ! -f "$TARBALL" ]; then
	echo "=== [1/6] fetching $TAG.tar.xz ==="
	for url in \
		"https://mirrors.tuna.tsinghua.edu.cn/kernel/v7.x/$TAG.tar.xz" \
		"https://cdn.kernel.org/pub/linux/kernel/v7.x/$TAG.tar.xz"; do
		echo "try $url"
		if curl -fL --retry 3 -o "$TARBALL" "$url"; then break; fi
		rm -f "$TARBALL"
	done
fi
if [ ! -f "$TARBALL" ]; then
	echo "error: failed to download $TAG.tar.xz; set TARBALL=/path/to/$TAG.tar.xz" >&2
	exit 1
fi

echo "=== [2/6] extracting ==="
rm -rf "$KDIR/$TAG"
tar -xf "$TARBALL" -C "$KDIR"
cd "$KDIR/$TAG"

echo "=== [3/6] installing sagit DTS + defconfig, applying patches ==="
cp "$ROOT/kernel/configs/sagit_defconfig" arch/arm64/configs/sagit_defconfig
cp "$ROOT/kernel/dts/msm8998-xiaomi-sagit.dts" arch/arm64/boot/dts/qcom/msm8998-xiaomi-sagit.dts

: > "$KDIR/patch-report.txt"
for p in "$ROOT"/kernel/patches/*.patch; do
	[ -f "$p" ] || continue
	base=$(basename "$p")
	if patch -p1 --forward --batch --dry-run <"$p" >/dev/null 2>&1; then
		if patch -p1 --forward --batch <"$p" >/dev/null 2>&1; then
			echo "APPLIED  $base" >>"$KDIR/patch-report.txt"
		else
			echo "FAILED   $base" >>"$KDIR/patch-report.txt"
		fi
	else
		echo "SKIPPED  $base (dry-run not applicable)" >>"$KDIR/patch-report.txt"
	fi
done
cat "$KDIR/patch-report.txt"

echo "=== [4/6] configuring ==="
make ARCH=arm64 sagit_defconfig
./scripts/kconfig/merge_config.sh -m .config "$ROOT/kernel/configs/mi6.fragment"
make ARCH=arm64 olddefconfig

echo "=== [5/6] building Image + dtbs + modules (jobs=$JOBS) ==="
make -j"$JOBS" ARCH=arm64 Image dtbs
make -j"$JOBS" ARCH=arm64 modules
KVER=$(make -s ARCH=arm64 kernelversion)
rm -rf "$KDIR/modules"
make ARCH=arm64 INSTALL_MOD_PATH="$KDIR/modules" modules_install

echo "=== [6/6] packaging ==="
gzip -9 -c arch/arm64/boot/Image >"$KDIR/Image.gz"
cat "$KDIR/Image.gz" arch/arm64/boot/dts/qcom/msm8998-xiaomi-sagit.dtb >"$KDIR/Image.gz-dtb"
tar -czf "$KDIR/modules.tar.gz" -C "$KDIR/modules" lib
cp .config "$KDIR/config-$KVER"
echo "$KVER" >"$KDIR/kver.txt"

ls -la "$KDIR/Image.gz-dtb" "$KDIR/modules.tar.gz" "$KDIR/config-$KVER"
echo "done. kernel=$KVER  build dir=$KDIR"
