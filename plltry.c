// SPDX-License-Identifier: GPL-2.0-only
/*
 * plltry - 绕过 OSM FSM 直接读写 perfcl(0x17816000) 的 APCS PLL
 * Copyright (C) 2026 walker83
 * 参数:
 *   setcpr=1  先把 CPRh apc1(perfcl) 开环钉 1112mV（同 osmfull mode>=7）
 *   newl=<n>  写 perfcl PLL_L_VAL (0x17816004) = n
 *   latchen=1 写后对 PLL_MODE 置 BIT(22)(PLL_UPDATE)
 * 用法: taskset -c 0 insmod plltry.ko newl=0x30
 */
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/of.h>
#include <linux/of_clk.h>

#define PLL_PA   0x17816000UL
#define CPR_APC1 0x179c4000UL

static int newl = -1;
module_param(newl, int, 0444);
static int setcpr = 0;
module_param(setcpr, int, 0444);
static int latchen = 0;
module_param(latchen, int, 0444);
static int seq = 0;
module_param(seq, int, 0444);
static int dumpapcs = 0;
module_param(dumpapcs, int, 0444);
static int rcgsel = -1;
module_param(rcgsel, int, 0444);
static int dumppll = 0;
module_param(dumppll, int, 0444);
static unsigned int userval = 0;
module_param(userval, uint, 0444);
static unsigned int cfgval = 0;
module_param(cfgval, uint, 0444);

static void __iomem *cpr_keep;

static int __init plltry_init(void)
{
	void __iomem *pll;
	u32 v;

	if (setcpr) {
		struct device_node *np = of_find_compatible_node(NULL, NULL,
						"qcom,gcc-msm8998");
		struct of_phandle_args spec;
		struct clk *clk;
		void __iomem *cpr;
		u32 i, step, cval;

		spec.np = np; spec.args_count = 1; spec.args[0] = 82;
		clk = np ? of_clk_get_from_provider(&spec) : ERR_PTR(-ENODEV);
		if (IS_ERR(clk)) {
			pr_err("plltry: rbcpr clk fail %ld\n", PTR_ERR(clk));
			return PTR_ERR(clk);
		}
		if (clk_prepare_enable(clk)) {
			pr_err("plltry: rbcpr clk enable fail\n");
			return -EIO;
		}
		cpr = ioremap(CPR_APC1, 0x4000);
		if (!cpr)
			return -ENOMEM;
		pr_info("plltry: apc1 VER=%#x ctl=%#x status=%#x\n",
			readl(cpr), readl(cpr + 0x3aa0), readl(cpr + 0x3aa4));
		step = (1112000 - 352000) / 4000;	/* 190 */
		cval = (step & 0xff) | ((step & 0xff) << 8) | BIT(29);
		for (i = 0; i < 26; i++)
			writel_relaxed(cval, cpr + 0x3a00 + i * 4);
		v = readl(cpr + 0x3aa0);
		v &= ~(GENMASK(10, 1) | GENMASK(28, 25) | GENMASK(24, 17));
		v |= (88u << 1) | (4u << 25) | (209u << 17) | BIT(0);
		writel(v, cpr + 0x3aa0);
		mb();
		pr_info("plltry: apc1 ctl=%#x status=%#x corner[0]=%#x\n",
			readl(cpr + 0x3aa0), readl(cpr + 0x3aa4),
			readl(cpr + 0x3a00));
		cpr_keep = cpr;	/* 保活：不 iounmap、不关时钟 */
	}

	if (dumpapcs) {
		void __iomem *apcs = ioremap(0x17811000UL, 0x1000);

		if (apcs) {
			pr_info("plltry: APCS CMD=%#x CFG=%#x M=%#x N=%#x D=%#x\n",
				readl_relaxed(apcs + 0x50), readl_relaxed(apcs + 0x54),
				readl_relaxed(apcs + 0x58), readl_relaxed(apcs + 0x5c),
				readl_relaxed(apcs + 0x60));
			iounmap(apcs);
		} else {
			pr_err("plltry: apcs ioremap fail\n");
		}
	}

	if (rcgsel >= 0) {
		void __iomem *apcs = ioremap(0x17811000UL, 0x1000);
		u32 cmd, cfg;
		int i;

		if (!apcs) {
			pr_err("plltry: apcs ioremap fail\n");
			return -ENOMEM;
		}
		cmd = readl(apcs + 0x50);
		cfg = readl(apcs + 0x54);
		pr_info("plltry: rcg before CMD=%#x CFG=%#x\n", cmd, cfg);
		cfg &= ~((u32)0xff | (GENMASK(10, 8)));
		cfg |= (u32)rcgsel << 8;
		writel_relaxed(cfg, apcs + 0x54);
		mb();
		writel_relaxed(cmd | BIT(0), apcs + 0x50);
		mb();
		for (i = 0; i < 500; i++) {
			if (!(readl(apcs + 0x50) & BIT(0)))
				break;
			udelay(1);
		}
		pr_info("plltry: rcg after CMD=%#x CFG=%#x (i=%d)\n",
			readl(apcs + 0x50), readl(apcs + 0x54), i);
		iounmap(apcs);
	}

	pll = ioremap(PLL_PA, 0x40);
	if (!pll) {
		pr_err("plltry: pll ioremap fail\n");
		return -ENOMEM;
	}
	if (dumppll) {
		int k;

		pr_info("plltry: PLL page:");
		for (k = 0; k < 16; k++)
			pr_cont(" %02x=%08x", k * 4, readl_relaxed(pll + k * 4));
		pr_cont("\n");
		pr_info("plltry: PLL page2:");
		for (k = 0x20; k < 0x48; k += 4)
			pr_cont(" %02x=%08x", k, readl_relaxed(pll + k));
		pr_cont("\n");
	}
	pr_info("plltry: before MODE=%#x L=%#x USER=%#x CFG=%#x STAT=%#x\n",
		readl_relaxed(pll + 0x00), readl_relaxed(pll + 0x04),
		readl_relaxed(pll + 0x0c), readl_relaxed(pll + 0x10),
		readl_relaxed(pll + 0x2c));
	if (seq && newl >= 0) {
		/* vendor clk_osm_setup_cluster_pll 序列 */
		pr_info("plltry: seq start newl=%#x\n", (u32)newl);
		writel_relaxed(0x0, pll + 0x00);
		writel_relaxed((u32)newl, pll + 0x04);
		writel_relaxed(userval ? userval : 0x01000008, pll + 0x0c);
		writel_relaxed(cfgval ? cfgval : 0x20004AA8, pll + 0x10);
		writel_relaxed(0x2, pll + 0x00);
		mb();
		udelay(10);
		writel_relaxed(0x6, pll + 0x00);
		mb();
		usleep_range(50, 75);
		writel_relaxed(0x7, pll + 0x00);
		mb();
		udelay(50);
		pr_info("plltry: seq done MODE=%#x L=%#x USER=%#x CFG=%#x STAT=%#x\n",
			readl_relaxed(pll + 0x00), readl_relaxed(pll + 0x04),
			readl_relaxed(pll + 0x0c), readl_relaxed(pll + 0x10),
			readl_relaxed(pll + 0x2c));
	} else if (newl >= 0) {
		writel_relaxed((u32)newl, pll + 0x04);
		mb();
		udelay(10);
		if (latchen) {
			v = readl_relaxed(pll + 0x00);
			writel_relaxed(v | BIT(22), pll + 0x00);
			mb();
			udelay(50);
		}
		pr_info("plltry: wrote L=%#x -> MODE=%#x L=%#x STAT=%#x\n",
			(u32)newl, readl_relaxed(pll + 0x00),
			readl_relaxed(pll + 0x04), readl_relaxed(pll + 0x2c));
	}
	iounmap(pll);
	return 0;
}

static void __exit plltry_exit(void)
{
	if (cpr_keep)
		iounmap(cpr_keep);
}
module_init(plltry_init);
module_exit(plltry_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("direct perfcl PLL L experiment");
