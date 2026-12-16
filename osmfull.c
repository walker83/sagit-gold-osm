// SPDX-License-Identifier: GPL-2.0-only
/*
 * osmfull - gold 簇 OSM 完整编程序列（社区 cpufreq-hw-8998 路线的模块化验证）
 * Copyright (C) 2026 walker83
 *
 * 与 lutwrite 的区别：补齐当年缺失的全部步骤
 *   1. Sequencer（APM/MEM-ACC crossover）经 qcom_scm_io_writel 写入
 *   2. LUT 填满 40 行（上次只写 25 行）
 *   3. cycle counter / 迟滞 / Boost FSM / Droop FSM
 *   4. ACD 编程并把 CPUSS 时钟切到 ACD
 *   5. 最后才 enable OSM + perf_state
 *
 * mode=0  SCM 只读诊断：对比 sequencer 区 SCM 读 vs ioremap 读
 * mode=1  完整写入，不 enable、不切 perf_state（安全试写）
 * mode=2  完整序列 + enable + 切 target 档
 */
#include <linux/module.h>
#include <linux/moduleparam.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/ioport.h>
#include <linux/clk.h>
#include <linux/of.h>
#include <linux/of_clk.h>
#include <linux/firmware/qcom/qcom_scm.h>

#define OSM_BASE	0x179c0000UL	/* osm-domain1(gold) 起始 0x179c2000 */
#define GOLD_OSM_PA	0x179c2000UL
#define GOLD_FD_PA	0x179c3000UL
#define GOLD_ACD_PA	0x17814800UL
#define SEQ_PA		(GOLD_OSM_PA + 0x300)	/* 0x179c2300 */

/* freq-domain 寄存器（驱动 msm8998_soc_data 偏移） */
#define F_REG_ENABLE	0x004
#define F_CC_ZERO	0x00c
#define F_SPM_HYST	0x01c
#define F_CC_DCVS_DIS	0x020
#define F_RET_MAP	0x024
#define F_LLM_FHYST	0x02c
#define F_LLM_VHYST	0x030
#define F_LLM_DIS	0x034
#define F_SEQ1		0x048
#define F_LLM_OVR	0x038	/* 原厂 LLM_SW_OVERRIDE_REG (0x1038-fd基) */
#define F_PDN_FSM	0x070
#define F_INDEX		0x150
#define F_FREQ		0x154
#define F_VOLT		0x158
#define F_OVR		0x15c
#define F_SPARE		0x164
#define F_CYCLE		0xf00
#define F_PERF		0xf10
#define ROW		32

/* Sequencer 序号（*4 后加 SEQ_PA） */
#define S_APM_TVC	15
#define S_APM_TPV	31
#define S_MEM_LVAL	32
#define S_MEM_0		55
#define S_APM_XVC	72
#define S_APM_PARAM	76
#define S_MEM_XVC	88

/* 原厂 perfcl 25 档表: {freq_data, override, spare, vc, mv} */
static const struct {
	u32 f, o; u8 sp, vc; u16 mv;
} lut[] = {
	{ 0x0004000f, 0x01200020, 1,  0,  660 },
	{ 0x05040012, 0x02200020, 1,  1,  670 },
	{ 0x05040016, 0x02200020, 1,  2,  687 },
	{ 0x05040019, 0x02200020, 1,  3,  699 },
	{ 0x0504001d, 0x03200020, 1,  4,  716 },
	{ 0x05040021, 0x03200020, 1,  5,  733 },
	{ 0x05040025, 0x03200020, 1,  6,  749 },
	{ 0x05040029, 0x04200020, 1,  7,  766 },
	{ 0x0404002c, 0x04230023, 1,  8,  779 },
	{ 0x0404002f, 0x04260026, 1,  9,  791 },
	{ 0x04040033, 0x05290029, 1, 10,  808 },
	{ 0x04040037, 0x052c002c, 1, 11,  824 },
	{ 0x0404003d, 0x06310031, 2, 12,  850 },
	{ 0x04040041, 0x06340034, 2, 13,  866 },
	{ 0x04040045, 0x06370037, 2, 14,  883 },
	{ 0x04040049, 0x073a003a, 2, 15,  900 },
	{ 0x0404004d, 0x073e003e, 2, 16,  916 },
	{ 0x04040050, 0x07400040, 2, 17,  929 },
	{ 0x04040055, 0x08440044, 2, 18,  950 },
	{ 0x04040059, 0x08470047, 2, 19,  966 },
	{ 0x0404005d, 0x094a004a, 2, 20,  983 },
	{ 0x04040061, 0x094e004e, 2, 21, 1000 },
	{ 0x04040065, 0x09510051, 3, 22, 1017 },
	{ 0x04040069, 0x0a540054, 3, 23, 1033 },
	{ 0x0404006d, 0x0a570057, 3, 24, 1050 },
};
#define NENT	ARRAY_SIZE(lut)
#define LUT_ROWS 40

static int mode = 0;
module_param(mode, int, 0644);
static int target = 20;		/* 1785.6 MHz 档 */
module_param(target, int, 0644);
static int newl = 93;		/* mode=5 用: 新 L 值 */
module_param(newl, int, 0644);
static int ndiv = 0;		/* mode=5 用: post_div bits[10:8], 0=不分会溢出 */
module_param(ndiv, int, 0644);

static void __iomem *fd, *acd, *osm;
static void __iomem *cpr_base;

static void acd_write_xfer(u8 reg, u32 val)
{
	int retry = 20;
	u32 rv;

	writel_relaxed(val, acd + reg);
	wmb();
	writel_relaxed(0, acd + 0x90);		/* write_ctl clear */
	rv = (reg / 4) << 1;
	writel_relaxed(rv | BIT(0), acd + 0x90);
	do {
		if (readl_relaxed(acd + 0x94) & BIT(reg / 4))
			return;
		udelay(2);
	} while (--retry);
	pr_warn("osmfull: ACD xfer reg %#x timeout\n", reg);
}

static int acd_autoxfer(u32 rmask)
{
	int retry = 20;

	writel_relaxed(rmask, acd + 0x80);	/* auto_xfer_cfg */
	writel_relaxed(0, acd + 0x84);		/* auto_xfer clear */
	writel_relaxed(1, acd + 0x84);		/* start */
	do {
		if (readl_relaxed(acd + 0x8c) & BIT(0))
			return 0;
		udelay(2);
	} while (--retry);
	pr_err("osmfull: ACD autoxfer timeout\n");
	return -ETIMEDOUT;
}

static int __init of_init(void)
{
	int i, ret, apm_vc = -1, acc_vc = -1;
	int acc_val[4], acc_idx = 0, last_spare = 1;
	u32 val;

	if (mode == 6) {
		/*
		 * 开启 CPR 时钟后只读 dump（上一轮挂死 = 时钟门控下读寄存器）
		 * apc0=pwrcl@0x179c8000  apc1=perfcl@0x179c4000
		 */
		struct device_node *np = of_find_compatible_node(NULL, NULL,
						"qcom,gcc-msm8998");
		/* GCC_HMSS_RBCPR_CLK = 82 (dt-bindings/clock/qcom,gcc-msm8998.h) */
		struct of_phandle_args spec;
		struct clk *clk;

		spec.np = np; spec.args_count = 1; spec.args[0] = 82;
		clk = np ? of_clk_get_from_provider(&spec) : ERR_PTR(-ENODEV);
		static const struct { const char *n; unsigned long pa; } cpr[2] = {
			{ "apc1", 0x179c4000UL }, { "apc0", 0x179c8000UL },
		};
		int k;

		if (IS_ERR(clk)) {
			pr_err("osmfull: rbcpr clk_get fail %ld\n", PTR_ERR(clk));
			return 0;
		}
		ret = clk_prepare_enable(clk);
		pr_info("osmfull: rbcpr clk enable ret=%d rate=%lu\n",
			ret, clk_get_rate(clk));
		if (ret)
			return 0;

		for (k = 0; k < 2; k++) {
			void __iomem *b = ioremap(cpr[k].pa, 0x4000);
			u32 v;

			if (!b)
				continue;
			v = readl(b + 0x0);
			pr_info("osmfull: %s VER=%#x\n", cpr[k].n, v);
			if (v && v != ~0u) {
				pr_info("osmfull: %s ctl=%#x status=%#x\n",
					cpr[k].n, readl(b + 0x3aa0),
					readl(b + 0x3aa4));
				for (i = 0; i < 26; i++)
					pr_info("osmfull: %s corner[%02d]=%#x\n",
						cpr[k].n, i,
						readl(b + 0x3a00 + i * 4));
			}
			iounmap(b);
		}
		/* 故意不 clk_disable：避免运行中再门控挂死 */
		return 0;
	}

	/*
	 * mode>=7: CPRh apc1 open-loop 编程（社区路线的电压闭环补全）
	 * 1. 开 gcc_hmss_rbcpr_clk（门控下读写 = 总线挂死，mode5 实证）
	 * 2. 编 26 个 corner：init/floor 全部先钉 1112mV（= 出厂最高档，
	 *    保证任何切档动作都不会把电压往下带），ro_sel=0、
	 *    delta=0、CL_DISABLE=BIT(29) 纯开环，CPR 闭环不跑。
	 * 3. ctl: BASE_VOLTAGE=352mV/step=4mV=88、MULT=4、DELAY=209、OSM_EN
	 */
	if (mode >= 7) {
		struct device_node *np = of_find_compatible_node(NULL, NULL,
						"qcom,gcc-msm8998");
		struct of_phandle_args spec;
		struct clk *clk;
		void __iomem *cpr1;
		u32 v;

		spec.np = np; spec.args_count = 1; spec.args[0] = 82;
		clk = np ? of_clk_get_from_provider(&spec) : ERR_PTR(-ENODEV);
		if (IS_ERR(clk)) {
			pr_err("osmfull: mode7 rbcpr clk fail %ld\n", PTR_ERR(clk));
			return PTR_ERR(clk);
		}
		ret = clk_prepare_enable(clk);
		if (ret) {
			pr_err("osmfull: mode7 clk enable fail %d\n", ret);
			return ret;
		}
		cpr1 = ioremap(0x179c4000UL, 0x4000);
		if (!cpr1)
			return -ENOMEM;

		pr_info("osmfull: apc1 VER=%#x\n", readl(cpr1 + 0x0));

		/*
		 * 1112mV → step = (1112000-352000)/4000 = 190（整除）
		 * 单次合成写入：init[7:0] | floor[15:8] | CL_DISABLE[29]
		 * 全 26 档钉死出厂最高 ceiling，切档绝不可能欠压。
		 */
		{
			u32 step = (1112000 - 352000) / 4000;	/* 190 */
			u32 cval = (step & 0xff) | ((step & 0xff) << 8) | BIT(29);

			for (i = 0; i < 26; i++) {
				writel(cval, cpr1 + 0x3a00 + i * 4);
				pr_info("osmfull: apc1 corner[%02d]=%#x\n", i,
					readl(cpr1 + 0x3a00 + i * 4));
			}
		}

		/* ctl @0x3aa0 */
		v = readl(cpr1 + 0x3aa0);
		v &= ~(GENMASK(10, 1) | GENMASK(28, 25) | GENMASK(24, 17));
		v |= (88u << 1) | (4u << 25) | (209u << 17) | BIT(0);
		writel(v, cpr1 + 0x3aa0);
		pr_info("osmfull: apc1 ctl=%#x status=%#x\n",
			v, readl(cpr1 + 0x3aa4));
		pr_info("osmfull: apc1 OSM_ENABLED=1 (safe 1112mV floor)\n");
		/* 不 iounmap/不 disable clk：保活 */
		cpr_base = cpr1;
	}

	if (mode == 11) {
		/*
		 * 只读：sequencer 微码 RAM + 分支表是否已被 XBL 装载
		 * gold core base 0x179c2000:
		 *   分支表 SEQ_CFG_BR_ADDR=0x170 (47 words)
		 *   微码   SEQ_MEM_ADDR=0x500 (128 words)
		 * 原厂期望首值: instr[0]=0xc2005000, br[0]=0x248
		 * 走 SCM 读（sequencer 区 SCM 已验证安全且与 MMIO 一致）
		 */
		unsigned long g = 0x179c2000UL;

		for (i = 0; i < 4; i++) {
			u32 v0 = 0, v1 = 0;

			qcom_scm_io_readl(g + 0x170 + i * 4, &v0);
			qcom_scm_io_readl(g + 0x500 + i * 4, &v1);
			pr_info("osmfull: mc br[%d]=%#x instr[%d]=%#x\n",
				i, v0, i, v1);
		}
		{
			void __iomem *b = ioremap(g + 0x500, 0x200);

			if (b) {
				pr_info("osmfull: mc io[0..3]=%#x %#x %#x %#x\n",
					readl(b), readl(b + 4),
					readl(b + 8), readl(b + 12));
				iounmap(b);
			}
		}
		return 0;
	}

	if (mode == 9) {
		/*
		 * SCM 全量 dump sequencer 参数槽 0..89（纯只读）
		 * gold: 0x179c2300 对照 silver: 0x179c1300
		 * 原厂 do_additional_setup 期望槽位：
		 *  [0]=l_val_base [2]=apm_mode_ctl [3]=apm_ctrl_status
		 *  [16]=cfg_rcgr [17]=GPLL_SEL [18]=pll_user_ctl
		 *  [21]=43 [29]=0x1f [33]=cmd_rcgr [34]=3
		 *  [82]=0x500 [83]=0x300 [84]=2 [85]=3
		 */
		static const struct { const char *n; unsigned long pa; } sq[2] = {
			{ "gold", 0x179c2300UL }, { "slv", 0x179c1300UL },
		};
		int k;

		for (k = 0; k < 2; k++) {
			for (i = 0; i < 90; i += 10) {
				u32 v[10];
				int j;

				for (j = 0; j < 10; j++) {
					v[j] = 0xdeadbeef;
					qcom_scm_io_readl(sq[k].pa + (i + j) * 4, &v[j]);
				}
				pr_info("osmfull: %s seq[%02d-%02d]=%#x %#x %#x %#x %#x %#x %#x %#x %#x %#x\n",
					sq[k].n, i, i + 9,
					v[0], v[1], v[2], v[3], v[4],
					v[5], v[6], v[7], v[8], v[9]);
			}
		}
		return 0;
	}

	if (mode == 5) {
		/*
		 * 只读 dump 两个 CPRh 控制器（apc0=pwrcl, apc1=perfcl）
		 * 全部走 SCM —— 裸 ioremap 读该区曾触发总线挂死。
		 * 偏移组来自原厂 panic 列表: PERF_CPRH_STATUS=0x179c7aa4
		 * = apc1 base + 0x3aa4 => pre-4.5 布局
		 *   corner[0..25] = base + 0x3a00 + 4*n
		 *   cpr_ctl     = base + 0x3aa0 (bit0 = OSM_ENABLED)
		 *   cpr_status  = base + 0x3aa4
		 */
		static const struct { const char *n; unsigned long pa; } cpr[2] = {
			{ "apc0", 0x179c8000UL }, { "apc1", 0x179c4000UL },
		};
		int k;

		for (k = 0; k < 2; k++) {
			unsigned long b = cpr[k].pa;
			u32 ver = 0, ctl = 0, stat = 0, corner = 0;
			int r;

			/* 先只读 1 个寄存器试探；若 SCM 拒绝则整区放弃 */
			r = qcom_scm_io_readl(b + 0x0, &ver);
			pr_info("osmfull: %s ver=%#x (scm ret %d)\n",
				cpr[k].n, ver, r);
			if (r)
				continue;

			qcom_scm_io_readl(b + 0x3aa0, &ctl);
			qcom_scm_io_readl(b + 0x3aa4, &stat);
			pr_info("osmfull: %s ctl=%#x status=%#x\n",
				cpr[k].n, ctl, stat);

			for (i = 0; i < 26; i++) {
				qcom_scm_io_readl(b + 0x3a00 + i * 4, &corner);
				pr_info("osmfull: %s corner[%02d]=%#x\n",
					cpr[k].n, i, corner);
			}
		}
		/* SAW4 PMIC 状态: 电压档位最终裁判 (原厂 panic 列表) */
		{
			static const struct { const char *n; unsigned long pa; } saw[2] = {
				{ "pwrcl_saw4", 0x17912c18UL },
				{ "perfcl_saw4", 0x17812c18UL },
			};
			int k;

			for (k = 0; k < 2; k++) {
				u32 v = 0;
				int r = qcom_scm_io_readl(saw[k].pa, &v);

				pr_info("osmfull: %s=%#x (scm ret %d)\n",
					saw[k].n, v, r);
			}
		}
		return 0;
	}

	if (request_mem_region(GOLD_FD_PA, 0x1000, "osmfull-fd") == NULL)
		return -EBUSY;
	if (request_mem_region(GOLD_OSM_PA, 0x1000, "osmfull-osm") == NULL) {
		release_mem_region(GOLD_FD_PA, 0x1000);
		return -EBUSY;
	}
	if (request_mem_region(GOLD_ACD_PA, 0x100, "osmfull-acd") == NULL) {
		release_mem_region(GOLD_OSM_PA, 0x1000);
		release_mem_region(GOLD_FD_PA, 0x1000);
		return -EBUSY;
	}
	fd = ioremap(GOLD_FD_PA, 0x1000);
	osm = ioremap(GOLD_OSM_PA, 0x1000);
	acd = ioremap(GOLD_ACD_PA, 0x100);
	if (!fd || !osm || !acd) {
		pr_err("osmfull: ioremap fail\n");
		return -ENOMEM;
	}

	pr_info("osmfull: fd=%#x (ioremap) osm_seq@%#lx\n",
		readl_relaxed(fd + F_REG_ENABLE), SEQ_PA);

	/* mode 0: SCM 诊断 —— 同一物理地址两种视图对比 */
	{
		static const int probe_idx[] = { S_MEM_0, S_MEM_0 + 1, S_MEM_LVAL,
						 S_APM_TVC, S_APM_XVC, S_APM_PARAM };
		for (i = 0; i < ARRAY_SIZE(probe_idx); i++) {
			u32 sv = 0xdeadbeef, iv;

			ret = qcom_scm_io_readl(SEQ_PA + probe_idx[i] * 4, &sv);
			iv = readl_relaxed(osm + 0x300 + probe_idx[i] * 4);
			pr_info("osmfull: seq[%2d] scm=%#x(%d) io=%#x\n",
				probe_idx[i], sv, ret, iv);
		}
	}
	if (mode == 4) {
		/* 只读两个 PLL 原始寄存器（pwrcl 已知 81->1555MHz 作锚点） */
		static const unsigned long base[2] = {0x17916000UL, 0x17816000UL};
		const char *nm[2] = {"pwrcl", "perfcl"};
		int k;

		for (k = 0; k < 2; k++) {
			void __iomem *pll = ioremap(base[k], 0x40);

			if (!pll)
				continue;
			pr_info("osmfull: %s MODE=%#x L=%#x USER=%#x CFG=%#x STAT=%#x\n",
				nm[k],
				readl_relaxed(pll + 0x00),
				readl_relaxed(pll + 0x04),
				readl_relaxed(pll + 0x0c),
				readl_relaxed(pll + 0x10),
				readl_relaxed(pll + 0x2c));
			iounmap(pll);
		}
		return 0;
	}

	if (mode == 0)
		return 0;

	/* ---- mode>=1: 完整社区序列 ---- */
	if (mode >= 3) {
		/* 先停 FSM，模拟冷启动编程环境 */
		writel_relaxed(0, fd + F_REG_ENABLE);
		mb(); udelay(100);
		pr_info("osmfull: OSM disabled for cold reprogram\n");
	}
	writel_relaxed(0, fd + F_PERF);		/* 先归零档 */
	mb(); udelay(500);

	/* 1. LUT 填满 40 行 */
	for (i = 0; i < LUT_ROWS; i++) {
		const typeof(lut[0]) *e = &lut[i < NENT ? i : NENT - 1];
		u32 off = i * ROW;
		u32 volt = ((u32)e->vc << 16) | (u32)e->mv;

		writel_relaxed(i, fd + F_INDEX + off);
		writel_relaxed(volt, fd + F_VOLT + off);
		writel_relaxed(e->f, fd + F_FREQ + off);
		writel_relaxed(e->o, fd + F_OVR + off);
		writel_relaxed(e->sp, fd + F_SPARE + off);
	}
	mb();

	/* 推导 APM/MEM-ACC 阈值（同驱动算法） */
	for (i = 0; i < NENT; i++) {
		if (apm_vc < 0 && lut[i].mv >= 800) apm_vc = i;
		if (acc_vc < 0 && lut[i].mv >= 852) acc_vc = i;
		if (lut[i].sp > last_spare && acc_idx < 3) {
			last_spare = lut[i].sp;
			acc_val[acc_idx++] = i - 1;
			acc_val[acc_idx++] = i;
		}
	}
	/* 驱动同款修正：acc_vc--（若低于 acc_val[3] 则把后一对下移） */
	if (acc_vc > 0) {
		acc_vc--;
		if (acc_vc < acc_val[3]) {
			acc_val[2] = acc_vc - 1;
			acc_val[3] = acc_vc;
		}
		if (acc_val[2] <= acc_val[1])
			acc_val[1] = acc_val[2] - 1;
		if (acc_val[1] <= acc_val[0])
			acc_val[0] = acc_val[1] - 1;
	}
	pr_info("osmfull: apm_vc=%d acc=%d,%d,%d,%d\n",
		apm_vc, acc_val[0], acc_val[1], acc_val[2], acc_val[3]);

	/* 2. Sequencer 经 SCM（社区文档的授权写通道） */
	ret = qcom_scm_io_writel(SEQ_PA + S_MEM_XVC * 4, NENT + 1);
	for (i = 0; i < 4 && !ret; i++)
		ret = qcom_scm_io_writel(SEQ_PA + (S_MEM_0 + i) * 4, acc_val[i]);
	if (!ret)
		ret = qcom_scm_io_writel(SEQ_PA + S_MEM_LVAL * 4,
					 lut[acc_val[3]].f & 0xff);
	writel_relaxed(NENT, fd + F_SEQ1);
	if (!ret)
		ret = qcom_scm_io_writel(SEQ_PA + S_APM_XVC * 4, NENT);
	if (!ret)
		ret = qcom_scm_io_writel(SEQ_PA + S_APM_TVC * 4, apm_vc);
	if (!ret)
		ret = qcom_scm_io_writel(SEQ_PA + S_APM_TPV * 4, apm_vc - 1);
	if (!ret)
		ret = qcom_scm_io_writel(SEQ_PA + S_APM_PARAM * 4,
					 0x39 | (u32)apm_vc << 6);
	if (ret) {
		pr_err("osmfull: SCM sequencer write failed: %d\n", ret);
		return ret;
	}
	pr_info("osmfull: sequencer via SCM OK\n");

	if (mode == 12 || mode == 13) {
		/*
		 * 原厂 clk_osm_do_additional_setup + setup_sequencer
		 * （qcom,osm-no-tz 全路径）移植，perfcl 值：
		 * 参数槽物理地址 + APM/mem-acc 常数 + 微码 RAM。
		 * SEQ(n) = osm + 0x300 + n*4；instr @+0x500；br @+0x170。
		 */
		static const u32 instr[] = {
			0xc2005000, 0x2c9e3b21, 0xc0ab2cdc, 0xc2882525, 0x359dc491,
			0x700a500b, 0x5001aefc, 0xaefd7000, 0x390938c8, 0xcb44c833,
			0xce56cd54, 0x341336e0, 0xa4baadba, 0xb480a493, 0x10004000,
			0x70005001, 0x1000500c, 0xc792c5a1, 0x501625e1, 0x3da335a2,
			0x50170006, 0x50150006, 0x1000c633, 0x1000acb3, 0xc422acb4,
			0xaefc1000, 0x700a500b, 0x70005001, 0x5010aefd, 0x5012700b,
			0xad41700c, 0x84e5adb9, 0xb3808566, 0x239b0003, 0x856484e3,
			0xb9800007, 0x2bad0003, 0xac3aa20b, 0x0003181b, 0x0003bb40,
			0xa30d239b, 0x500c181b, 0x5011500f, 0x181b3413, 0x853984b9,
			0x0003bd80, 0xa0012ba4, 0x72050803, 0x500e1000, 0x500c1000,
			0x1c011c0a, 0x3b181c06, 0x1c073b43, 0x1c061000, 0x1c073983,
			0x1c02500c, 0x10001c0a, 0x70015002, 0x81031000, 0x70025003,
			0x70035004, 0x3b441000, 0x81553985, 0x70025003, 0x50054003,
			0xa1467009, 0x0003b1c0, 0x4005238b, 0x835a1000, 0x855c84db,
			0x1000a51f, 0x84de835d, 0xa52c855c, 0x50061000, 0x39cd3a4c,
			0x3ad03a8f, 0x10004006, 0x70065007, 0xa00f2c12, 0x08034007,
			0xaefc7205, 0xaefd700d, 0xa9641000, 0x40071c1a, 0x700daefc,
			0x1000aefd, 0x70065007, 0x50101c16, 0x40075012, 0x700daefc,
			0x2411aefd, 0xa8211000, 0x0803a00f, 0x500c7005, 0x1c1591e0,
			0x500f5014, 0x10005011, 0x500c2bd4, 0x0803a00f, 0x10007205,
			0xa00fa9d1, 0x0803a821, 0xa9d07005, 0x91e0500c, 0x500f1c15,
			0x10005011, 0x1c162bce, 0x50125010, 0xa022a82a, 0x70050803,
			0x1c1591df, 0x5011500f, 0x5014500c, 0x0803a00f, 0x10007205,
			0x501391a4, 0x22172217, 0x70075008, 0xa9634008, 0x1c1a0006,
			0x70085009, 0x10004009, 0x00008ed9, 0x3e05c8dd, 0x1c033604,
			0xabaf1000, 0x856284e1, 0x0003bb80, 0x1000239f, 0x0803a037,
			0x10007205, 0x8dc61000, 0x38a71c2a, 0x1c2a8dc4, 0x100038a6,
			0x1c2a8dc5, 0x8dc73867, 0x38681c2a, 0x8c491000, 0x8d4b8cca,
			0x10001c00, 0x8ccd8c4c, 0x1c008d4e, 0x8c4f1000, 0x8d518cd0,
			0x10001c00, 0xa759a79a, 0x1000a718, 0xbf80af9b, 0x00001000,
		};
		static const u32 br[] = {
			0x248, 0x20e, 0x21c, 0xf6, 0x112,
			0x11c, 0xe4, 0xea, 0xc6, 0xd6,
			0x126, 0x108, 0x184, 0x1a8, 0x1b0,
			0x134, 0x158, 0x16e, 0x14a, 0xc2,
			0x190, 0x1d2, 0x1cc, 0x1d4, 0x1e8,
			0x0, 0x1f6, 0x32, 0x66, 0xb0,
			0xa6, 0x1fc, 0x3c, 0x44, 0x5c,
			0x60, 0x204, 0x30, 0x22a, 0x234,
			0x23e, 0x0, 0x250, 0x0, 0x0, 0x9a,
			0x20c,
		};
		static const u32 macc_val[9] = { 0, 0, 0x80000000u,
						  0, 0, 0, 0, 0, 1 };
		int tvc = -1;

/*
 * mode==13: 全部走 SCM —— 实测证明 Sequencer 区 MMIO 写被
 * 静默丢弃（writel 后 SCM 读回仍是 boot 值），只有 SCM 通道生效。
 */
#define SQW(n, v)	do { \
				if (mode == 13) { \
					ret = qcom_scm_io_writel(SEQ_PA + (n) * 4, (v)); \
					if (ret) \
						pr_err("osmfull: m13 scm seq[%d] ret=%d\n", (n), ret); \
				} else { \
					writel_relaxed((v), osm + 0x300 + (n) * 4); \
				} \
			} while (0)

		for (i = 0; i < NENT; i++)
			if (tvc < 0 && lut[i].mv >= 832)
				tvc = i;
		if (tvc < 0)
			tvc = apm_vc;
		pr_info("osmfull: m12 tvc=%d apm_vc=%d acc=%d,%d,%d,%d\n",
			tvc, apm_vc, acc_val[0], acc_val[1],
			acc_val[2], acc_val[3]);

		writel_relaxed(0xFu << 16, fd + 0x28);	/* SPM_CC_CTRL */

		/* PLL */
		SQW(0, 0x17816004u);	/* l_val_base */
		SQW(21, 43);		/* PLL_MIN_LVAL */
		SQW(18, 0x1781600cu);	/* apcs_pll_user_ctl */
		SQW(19, 0x11F);		/* PLL_POST_DIV2 */
		SQW(29, 0x1F);		/* PLL_POST_DIV1 */

		/* APM */
		SQW(2, 0x179d0010u);	/* apm_mode_ctl (perfcl) */
		SQW(3, 0x179d0018u);	/* apm_ctrl_status */
		SQW(77, 0);		/* APM_MX_MODE */
		SQW(78, 0);		/* APM_MX_MODE_VAL */
		SQW(79, 0x1F);		/* APM_MODE_SWITCH_MASK */
		SQW(80, 2);		/* APM_APC_MODE */
		SQW(81, 3);		/* APM_APC_MODE_VAL */

		/* GFMUX */
		SQW(16, 0x17811054u);	/* apcs_cfg_rcgr (perfcl) */
		SQW(33, 0x17811050u);	/* apcs_cmd_rcgr */
		SQW(34, 3);		/* RCG_UPDATE */
		SQW(17, 0x400);		/* GPLL_SEL */
		SQW(82, 0x500);		/* PLL_EARLY_SEL */
		SQW(83, 0x300);		/* PLL_MAIN_SEL */
		SQW(84, 2);		/* RCG_UPDATE_SUCCESS */
		SQW(85, 3);		/* RCG_UPDATE */

		/* ITM handoff */
		SQW(37, 0x179d143cu);	/* itm_present */
		SQW(38, 0);
		SQW(39, 1);		/* perfcl: CL0 en / CL1 dis */

		/* apm_vc_setup 的 secure 分支增量槽 */
		SQW(1, tvc);
		SQW(8, (u32)GOLD_OSM_PA + 0x304);	/* &SEQ(1) */
		SQW(73, 0x3b | ((u32)tvc << 6));
		SQW(76, 0x39 | ((u32)tvc << 6));

		/* mem-acc */
		SQW(51, 1); SQW(52, 2); SQW(53, 3); SQW(54, 4);
		SQW(59, 0xff);
		SQW(55, acc_val[0]); SQW(56, acc_val[1]);
		SQW(57, acc_val[2]); SQW(58, acc_val[3]);
		SQW(49, (u32)GOLD_OSM_PA + 0x370);	/* &SEQ(28) */
		for (i = 0; i < 9; i++)
			SQW(60 + i, macc_val[i]);

		/* 微码 RAM */
		for (i = 0; i < ARRAY_SIZE(instr); i++) {
			if (mode == 13)
				qcom_scm_io_writel(GOLD_OSM_PA + 0x500 + i * 4,
						   instr[i]);
			else
				writel_relaxed(instr[i], osm + 0x500 + i * 4);
		}
		for (i = 0; i < ARRAY_SIZE(br); i++) {
			if (mode == 13)
				qcom_scm_io_writel(GOLD_OSM_PA + 0x170 + i * 4,
						   br[i]);
			else
				writel_relaxed(br[i], osm + 0x170 + i * 4);
		}
		mb();
#undef SQW
		{
			u32 c0 = 0, c1 = 0, b0 = 0, b1 = 0;

			if (mode == 13) {
				qcom_scm_io_readl(GOLD_OSM_PA + 0x500, &c0);
				qcom_scm_io_readl(GOLD_OSM_PA + 0x500 + 149 * 4, &c1);
				qcom_scm_io_readl(GOLD_OSM_PA + 0x170, &b0);
				qcom_scm_io_readl(GOLD_OSM_PA + 0x170 + 46 * 4, &b1);
			} else {
				c0 = readl_relaxed(osm + 0x500);
				c1 = readl_relaxed(osm + 0x500 + 149 * 4);
				b0 = readl_relaxed(osm + 0x170);
				b1 = readl_relaxed(osm + 0x170 + 46 * 4);
			}
			pr_info("osmfull: m%d mc chk=%#x/%#x br0=%#x last=%#x\n",
				mode, c0, c1, b0, b1);
		}
		pr_info("osmfull: m%d additional_setup + microcode loaded\n", mode);
	}

	if (mode == 1) {
		pr_info("osmfull: mode1 stop before FSM/ACD/enable\n");
		return 0;
	}
	writel_relaxed(0, fd + F_REG_ENABLE);	/* 彻底 reset FSM */
	writel_relaxed(0, fd + 0x70);		/* pdn_fsm_ctrl 清零 */
	udelay(100);

	/* 3. cycle counter（XO ratio 9 + XO edge + enable） */
	writel_relaxed(((10 - 1) << 1) | BIT(8) | BIT(0), fd + F_CYCLE);

	/* 4. 迟滞与 DCVS */
	writel_relaxed((200ULL << 16) | 200, fd + F_SPM_HYST);
	writel_relaxed(BIT(0), fd + F_CC_ZERO);
	writel_relaxed(0, fd + F_RET_MAP);
	writel_relaxed(0, fd + F_CC_DCVS_DIS);
	writel_relaxed((65535ULL << 16) | 65535, fd + F_LLM_FHYST);
	writel_relaxed((65535ULL << 16) | 65535, fd + F_LLM_VHYST);
	writel_relaxed(0, fd + F_LLM_DIS);

	/* 5. Boost FSM 三组定时器 */
	{
		static const u16 tb[] = { 0x74, 0x84, 0x94 };
		int g;
		for (g = 0; g < 3; g++) {
			writel_relaxed((1000ULL << 16) | 2000, fd + tb[g]);
			writel_relaxed((2000ULL << 16) | 2000, fd + tb[g] + 4);
			writel_relaxed(200, fd + tb[g] + 8);
		}
	}
	writel_relaxed(5, fd + 0xa0);		/* boost sync delay */

	/* 6. Droop */
	writel_relaxed((100ULL << 16) | 100, fd + 0xac);	/* unstall */
	writel_relaxed((50ULL << 16) | 50, fd + 0xb0);		/* wait-rel */
	writel_relaxed(1, fd + 0xbc);		/* droop sync */
	writel_relaxed(1, fd + 0xa8);		/* release */
	writel_relaxed(100, fd + 0xb8);		/* timer */
	val = readl_relaxed(fd + 0xa4);
	writel_relaxed(val | BIT(3) | BIT(17) | BIT(31), fd + 0xa4);

	/* 7. pdn_fsm_ctrl: CC/PS/DCVS boost + droop 使能 */
	val = readl_relaxed(fd + F_PDN_FSM);
	writel_relaxed(val | BIT(0) | BIT(1) | BIT(2) | BIT(3) |
		       BIT(4) | BIT(5), fd + F_PDN_FSM);
	writel_relaxed(BIT(0), fd + 0xc0);	/* pll override droop */
	mb();

	/* 8. ACD（驱动 acd_data 值） */
	writel_relaxed(38417, acd + 0x08);	/* tl_delay */
	writel_relaxed(0x2b5ffd, acd + 0x04);	/* acd_ctrl */
	writel_relaxed(0x501, acd + 0x28);	/* softstart */
	writel_relaxed(0x2cf9ae8, acd + 0x30);	/* ext_intf0 */
	writel_relaxed(0x15, acd + 0x88);	/* auto_xfer_val */
	wmb();
	ret = acd_autoxfer(BIT(1) | BIT(2) | BIT(10) | BIT(12));
	if (ret)
		return ret;
	acd_write_xfer(0x3c, 1);		/* gfmux: CPUSS→ACD 时钟 */
	acd_write_xfer(0x34, 1);		/* dcvs_sw */
	acd_write_xfer(0x34, 0);
	udelay(1);
	acd_write_xfer(0x30, 0x2cf9afe);	/* ext_intf1 */
	writel_relaxed(BIT(1) | BIT(2) | BIT(10) | BIT(12) | BIT(15),
		       acd + 0x80);
	udelay(5);
	pr_info("osmfull: ACD done\n");

	/* 9. 最后 enable OSM */
	writel_relaxed(1, fd + F_REG_ENABLE);
	udelay(5);
	pr_info("osmfull: OSM enabled, en=%#x\n",
		readl_relaxed(fd + F_REG_ENABLE));

	/* 10. 切目标档（写后绝不回读 perf_state 0xf10 本身）
	 * mode>=8: 带原厂 perfcl 的 LLM_SW_OVERRIDE 握手
	 * <0x8fff003d 0x8fff0041 0x0fff003d> —— 高bit置起=冻结LLM自动投票，
	 * 写完 perf_state 后低权限值交还。
	 */
	if (target >= 0 && target < (int)NENT) {
		mdelay(2);
		if (mode >= 8) {
			writel_relaxed(0x8fff003d, fd + F_LLM_OVR);
			writel_relaxed(0x8fff0041, fd + F_LLM_OVR);
			udelay(1);
		}
		writel_relaxed(target, fd + F_PERF);
		if (mode >= 8) {
			udelay(1);
			writel_relaxed(0x0fff003d, fd + F_LLM_OVR);
		}
		mb();
		pr_info("osmfull: perf_state <- %d (llm-overr handshook)\n",
			target);
	}

	/* 11. OSM 状态机健康度（仅 status/int 类寄存器，避开 0xf10） */
	if (mode >= 8) {
		void __iomem *pll;

		mdelay(10);
		pr_info("osmfull: cc_stat=%#x dev_intr=%#x met_intr=%#x wdog=%#x wdog_ctr=%#x\n",
			readl_relaxed(fd + 0xf04), readl_relaxed(fd + 0xf14),
			readl_relaxed(fd + 0xf2c), readl_relaxed(fd + 0xc00),
			readl_relaxed(fd + 0xc74));
		pll = ioremap(0x17816000UL, 0x40);
		if (pll) {
			pr_info("osmfull: post perfcl MODE=%#x L=%#x USER=%#x CFG=%#x STAT=%#x\n",
				readl(pll + 0x00), readl(pll + 0x04),
				readl(pll + 0x0c), readl(pll + 0x10),
				readl(pll + 0x2c));
			iounmap(pll);
		}
	}
	return 0;
}

static void __exit of_exit(void)
{
	if (acd) iounmap(acd);
	if (osm) iounmap(osm);
	if (fd) iounmap(fd);
	release_mem_region(GOLD_ACD_PA, 0x100);
	release_mem_region(GOLD_OSM_PA, 0x1000);
	release_mem_region(GOLD_FD_PA, 0x1000);
}
module_init(of_init);
module_exit(of_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("gold OSM full programming sequence");
