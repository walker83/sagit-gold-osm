// SPDX-License-Identifier: GPL-2.0-only
/* goldclk - OSM 关闭态下直接设定 perfcl(gold) 频率:
 *   1) CPRh apc1 开环调压到目标档位电压 (rbcpr clk 必须先开)
 *   2) 写 perfcl PLL L_VAL (MODE=7 运行中直接生效)
 *   3) APCS RCG 源切到 PLL (CFG=0x500 PLL early / 0x300 PLL main, div=1)
 * Copyright (C) 2026 walker83
 */
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/clk.h>
#include <linux/of.h>
#include <linux/of_clk.h>

static const struct { u32 f, o; u8 sp, vc; u16 mv; } lut[] = {
	{ 0x0004000f, 0x01200020, 1,  0,  660 }, /* 300.0 */
	{ 0x05040012, 0x02200020, 1,  1,  670 }, /* 345.6 */
	{ 0x05040016, 0x02200020, 1,  2,  687 }, /* 422.4 */
	{ 0x05040019, 0x02200020, 1,  3,  699 }, /* 480.0 */
	{ 0x0504001d, 0x03200020, 1,  4,  716 }, /* 556.8 */
	{ 0x05040021, 0x03200020, 1,  5,  733 }, /* 633.6 */
	{ 0x05040025, 0x03200020, 1,  6,  749 }, /* 710.4 */
	{ 0x05040029, 0x04200020, 1,  7,  766 }, /* 787.2 */
	{ 0x0404002c, 0x04230023, 1,  8,  779 }, /* 844.8 */
	{ 0x0404002f, 0x04260026, 1,  9,  791 }, /* 902.4 */
	{ 0x04040033, 0x05290029, 1, 10,  808 }, /* 979.2 */
	{ 0x04040037, 0x052c002c, 1, 11,  824 }, /* 1056.0 */
	{ 0x0404003d, 0x06310031, 2, 12,  850 }, /* 1171.2 */
	{ 0x04040041, 0x06340034, 2, 13,  866 }, /* 1248.0 */
	{ 0x04040045, 0x06370037, 2, 14,  883 }, /* 1324.8 */
	{ 0x04040049, 0x073a003a, 2, 15,  900 }, /* 1401.6 */
	{ 0x0404004d, 0x073e003e, 2, 16,  916 }, /* 1478.4 */
	{ 0x04040050, 0x07400040, 2, 17,  929 }, /* 1536.0 */
	{ 0x04040055, 0x08440044, 2, 18,  950 }, /* 1632.0 */
	{ 0x04040059, 0x08470047, 2, 19,  966 }, /* 1708.8 */
	{ 0x0404005d, 0x094a004a, 2, 20,  983 }, /* 1785.6 */
	{ 0x04040061, 0x094e004e, 2, 21, 1000 }, /* 1862.4 */
	{ 0x04040065, 0x09510051, 3, 22, 1017 }, /* 1939.2 */
	{ 0x04040069, 0x0a540054, 3, 23, 1033 }, /* 2016.0 */
	{ 0x0404006d, 0x0a570057, 3, 24, 1050 }, /* 2092.8 */
};
#define NENT ARRAY_SIZE(lut)

static int idx = 15;
module_param(idx, int, 0644);
static int mv = 0;
module_param(mv, int, 0644);
static int rcg = 0x500;
module_param(rcg, int, 0644);
static int docpr = 1;
module_param(docpr, int, 0644);
static int do_pll = 1;
module_param(do_pll, int, 0644);

static struct clk *cprclk;
static void __iomem *cpr1;

static int set_cpr(int mv_t)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "qcom,gcc-msm8998");
	struct of_phandle_args spec;
	u32 step, cval, v;
	int i;

	if (!cpr1) {
		spec.np = np; spec.args_count = 1; spec.args[0] = 82;
		cprclk = np ? of_clk_get_from_provider(&spec) : ERR_PTR(-ENODEV);
		if (IS_ERR(cprclk)) { pr_err("goldclk: rbcpr clk_get fail\n"); return -EINVAL; }
		if (clk_prepare_enable(cprclk)) { pr_err("goldclk: rbcpr clk en fail\n"); return -EIO; }
		cpr1 = ioremap(0x179c4000UL, 0x4000);
		if (!cpr1) return -ENOMEM;
	}
	step = (mv_t * 1000 - 352000) / 4000;
	cval = (step & 0xff) | ((step & 0xff) << 8) | BIT(29);
	for (i = 0; i < 26; i++)
		writel_relaxed(cval, cpr1 + 0x3a00 + i * 4);
	mb();
	v = readl_relaxed(cpr1 + 0x3aa0);
	v &= ~(GENMASK(10, 1) | GENMASK(28, 25) | GENMASK(24, 17));
	v |= (88u << 1) | (4u << 25) | (209u << 17) | BIT(0);
	writel_relaxed(v, cpr1 + 0x3aa0);
	mb();
	pr_info("goldclk: CPRh mv=%d step=%u ctl=%#x status=%#x corner0=%#x\n",
		mv_t, step, readl_relaxed(cpr1 + 0x3aa0), readl_relaxed(cpr1 + 0x3aa4),
		readl_relaxed(cpr1 + 0x3a00));
	return 0;
}

static int __init g_init(void)
{
	void __iomem *pll = ioremap(0x17816000UL, 0x40);
	void __iomem *r = ioremap(0x17811000UL, 0x1000);
	u32 l, cmd;
	int i, mv_t;

	if (!pll || !r) return -ENOMEM;
	if (idx < 0 || idx >= NENT) return -EINVAL;
	mv_t = mv ? mv : lut[idx].mv;
	pr_info("goldclk: start idx=%d mv=%d rcg=%#x\n", idx, mv_t, rcg);
	if (docpr) {
		int ret = set_cpr(mv_t);
		if (ret) return ret;
		udelay(50);
	}
	if (do_pll) {
		l = lut[idx].f & 0xff;
		writel_relaxed(l, pll + 0x04);
		mb();
		udelay(5);
	}
	if (rcg >= 0) {
		writel_relaxed((u32)rcg, r + 0x54);
		mb();
		cmd = readl_relaxed(r + 0x50);
		writel_relaxed(cmd | BIT(0), r + 0x50);
		mb();
		for (i = 0; i < 500; i++) {
			if (!(readl_relaxed(r + 0x50) & BIT(0))) break;
			udelay(1);
		}
	}
	mdelay(2);
	pr_info("goldclk: done RCG CMD=%#x CFG=%#x | PLL MODE=%#x L=%#x USER=%#x STAT=%#x\n",
		readl_relaxed(r + 0x50), readl_relaxed(r + 0x54),
		readl_relaxed(pll + 0x00), readl_relaxed(pll + 0x04),
		readl_relaxed(pll + 0x0c), readl_relaxed(pll + 0x2c));
	return 0;
}
static void __exit g_exit(void) {}
module_init(g_init); module_exit(g_exit);
MODULE_LICENSE("GPL");
