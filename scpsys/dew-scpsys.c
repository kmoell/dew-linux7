// SPDX-License-Identifier: GPL-2.0
/*
 * MT6768 power domain driver for Android Common 7.3.1.
 * Register map and sequences follow MiCode mtk-scpsys-mt6768.c
 * (cc23c641b9a489ec9c26c552953d901782b26365). Experimental.
 *
 * Only binds to the non-standard compatible "mediatek,mt6768-dew-scpsys"
 * so that the stock DTS node stays untouched until verified on hardware.
 */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/delay.h>
#include <linux/mfd/syscon.h>
#include <linux/regmap.h>
#include <linux/pm_domain.h>
#include <linux/slab.h>
#include "mt6768-power.h"

#define PD(x) MT6768_POWER_DOMAIN_##x
#define PD_NR MT6768_POWER_DOMAIN_NR

#define PWR_RST_B_BIT		BIT(0)
#define PWR_ISO_BIT		BIT(1)
#define PWR_ON_BIT		BIT(2)
#define PWR_ON_2ND_BIT		BIT(3)
#define PWR_CLK_DIS_BIT		BIT(4)

#define POLL_DELAY_US		10
#define POLL_TIMEOUT_US		10000

#define BP_IFR(set, clr, sta, mask)	{ .set = (set), .clr = (clr), .sta = (sta), .mask = (mask), .ign_ack = true }
#define BP_SMI(set, clr, sta, mask)	{ .set = (set), .clr = (clr), .sta = (sta), .mask = (mask), .smi = true, .ign_ack = true }

struct dew_bp {
	u32 set, clr, sta, mask;
	bool smi;
	bool ign_ack;
};

struct dew_domain_data {
	const char *name;
	u32 sta_mask;
	u32 ctl_offs;
	u32 sram_pdn;
	u32 sram_ack;
	const struct dew_bp *bp;
	int nbp;
};

struct dew_scp;

struct dew_domain {
	struct generic_pm_domain genpd;
	const struct dew_domain_data *d;
	struct dew_scp *scp;
};

struct dew_scp {
	struct device *dev;
	void __iomem *base;
	struct regmap *infracfg;
	struct regmap *smi;
	struct genpd_onecell_data pd_data;
	struct generic_pm_domain *domains[PD_NR];
};

static const struct dew_bp bp_md[] = {
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(7)),
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(3) | BIT(4)),
	BP_IFR(0x2A8, 0x2AC, 0x258, BIT(6)),
};
static const struct dew_bp bp_conn[] = {
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(13)),
	BP_IFR(0x2A8, 0x2AC, 0x258, BIT(18)),
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(14) | BIT(16)),
};
static const struct dew_bp bp_dpy[] = {
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(0) | BIT(5) | BIT(23) | BIT(26)),
	BP_IFR(0x2A8, 0x2AC, 0x258,
	       BIT(10) | BIT(11) | BIT(12) | BIT(13) | BIT(14) | BIT(15) | BIT(16) | BIT(17)),
	BP_IFR(0x2A0, 0x2A4, 0x228,
	       BIT(1) | BIT(2) | BIT(3) | BIT(4) | BIT(10) | BIT(11) | BIT(21) | BIT(22)),
};
static const struct dew_bp bp_disp[] = {
	BP_IFR(0x2A8, 0x2AC, 0x258, BIT(19) | BIT(20) | BIT(30) | BIT(31)),
	BP_IFR(0x2A8, 0x2AC, 0x258, BIT(16) | BIT(17)),
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(10) | BIT(11)),
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(1) | BIT(2)),
};
static const struct dew_bp bp_mfg[] = {
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(25)),
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(21) | BIT(22)),
};
static const struct dew_bp bp_isp[] = {
	BP_IFR(0x2A8, 0x2AC, 0x258, BIT(20)),
	BP_SMI(0x3C4, 0x3C8, 0x3C0, BIT(2)),
};
static const struct dew_bp bp_cam[] = {
	BP_IFR(0x2A8, 0x2AC, 0x258, BIT(19) | BIT(21)),
	BP_SMI(0x3C4, 0x3C8, 0x3C0, BIT(3)),
	BP_IFR(0x2A0, 0x2A4, 0x228, BIT(20)),
};
static const struct dew_bp bp_venc[] = {
	BP_IFR(0x2A8, 0x2AC, 0x258, BIT(31)),
	BP_SMI(0x3C4, 0x3C8, 0x3C0, BIT(4)),
};
static const struct dew_bp bp_vdec[] = {
	BP_IFR(0x2A8, 0x2AC, 0x258, BIT(30)),
	BP_SMI(0x3C4, 0x3C8, 0x3C0, BIT(1)),
};

#define DEW_DOM_BP(_name, _mask, _ctl, _pdn, _ack, _bp) \
	{ .name = _name, .sta_mask = _mask, .ctl_offs = _ctl, \
	  .sram_pdn = _pdn, .sram_ack = _ack, \
	  .bp = _bp, .nbp = ARRAY_SIZE(_bp) }
#define DEW_DOM(_name, _mask, _ctl, _pdn, _ack) \
	{ .name = _name, .sta_mask = _mask, .ctl_offs = _ctl, \
	  .sram_pdn = _pdn, .sram_ack = _ack }

static const struct dew_domain_data domain_data[PD_NR] = {
	[PD(MD)]	  = DEW_DOM_BP("md", BIT(0), 0x320, 0, 0, bp_md),
	[PD(CONN)]	  = DEW_DOM_BP("conn", BIT(1), 0x32C, 0, 0, bp_conn),
	[PD(DPY)]	  = DEW_DOM_BP("dpy", BIT(2), 0x31C, 0, 0, bp_dpy),
	[PD(DISP)]	  = DEW_DOM_BP("disp", BIT(5), 0x30C, BIT(8), BIT(12), bp_disp),
	[PD(MFG)]	  = DEW_DOM_BP("mfg", BIT(11), 0x338, BIT(8), BIT(12), bp_mfg),
	[PD(ISP)]	  = DEW_DOM_BP("isp", BIT(6), 0x308, BIT(8), BIT(12), bp_isp),
	[PD(IFR)]	  = DEW_DOM("ifr", BIT(3), 0x318, BIT(8), BIT(12)),
	[PD(MFG_CORE0)]	  = DEW_DOM("mfg_core0", BIT(12), 0x34C, BIT(8), BIT(12)),
	[PD(MFG_CORE1)]	  = DEW_DOM("mfg_core1", BIT(13), 0x310, BIT(8), BIT(12)),
	[PD(MFG_ASYNC)]	  = DEW_DOM("mfg_async", BIT(14), 0x334, 0, 0),
	[PD(CAM)]	  = DEW_DOM_BP("cam", BIT(7), 0x344, GENMASK(9, 8), GENMASK(13, 12), bp_cam),
	[PD(VENC)]	  = DEW_DOM_BP("venc", BIT(9), 0x304, BIT(8), BIT(12), bp_venc),
	[PD(VDEC)]	  = DEW_DOM_BP("vdec", BIT(8), 0x370, BIT(8), BIT(12), bp_vdec),
};

static const struct {
	int parent;
	int child;
} subdomains[] = {
	{ PD(MFG_ASYNC), PD(MFG) },
	{ PD(DISP), PD(ISP) },
	{ PD(MFG), PD(MFG_CORE0) },
	{ PD(MFG), PD(MFG_CORE1) },
	{ PD(DISP), PD(CAM) },
	{ PD(DISP), PD(VDEC) },
	{ PD(DISP), PD(VENC) },
};

#define DEW_STA_OFF	0x180
#define DEW_PWR_ACK_OFF	0x184

static bool dew_domain_is_on(struct dew_scp *scp, const struct dew_domain_data *d)
{
	return !!(readl(scp->base + DEW_STA_OFF) & d->sta_mask);
}

static struct regmap *dew_bp_map(struct dew_scp *scp, const struct dew_bp *bp)
{
	if (bp->smi)
		return scp->smi;
	return scp->infracfg;
}

static int dew_bp_enable(struct dew_scp *scp, const struct dew_bp *bp)
{
	struct regmap *map = dew_bp_map(scp, bp);
	u32 val;
	int ret;

	if (!map)
		return -EPROBE_DEFER;
	ret = regmap_write(map, bp->set, bp->mask);
	if (ret)
		return ret;
	return regmap_read_poll_timeout_atomic(map, bp->sta, val,
					       (val & bp->mask) == bp->mask,
					       POLL_DELAY_US, POLL_TIMEOUT_US);
}

static int dew_bp_disable(struct dew_scp *scp, const struct dew_bp *bp)
{
	struct regmap *map = dew_bp_map(scp, bp);
	u32 val;
	int ret;

	if (!map)
		return -EPROBE_DEFER;
	ret = regmap_write(map, bp->clr, bp->mask);
	if (ret)
		return ret;
	if (bp->ign_ack)
		return 0;
	return regmap_read_poll_timeout_atomic(map, bp->sta, val,
					       !(val & bp->mask),
					       POLL_DELAY_US, POLL_TIMEOUT_US);
}

static int dew_power_on(struct generic_pm_domain *genpd)
{
	struct dew_domain *pd = container_of(genpd, struct dew_domain, genpd);
	struct dew_scp *scp = pd->scp;
	const struct dew_domain_data *d = pd->d;
	void __iomem *ctl = scp->base + d->ctl_offs;
	u32 val, ack;
	int ret, i;

	val = readl(ctl) | PWR_ON_BIT;
	writel(val, ctl);
	ret = readl_poll_timeout_atomic(scp->base + DEW_STA_OFF, ack,
					(ack & d->sta_mask) == d->sta_mask,
					POLL_DELAY_US, POLL_TIMEOUT_US);
	if (ret)
		goto err;

	udelay(50);
	val |= PWR_ON_2ND_BIT;
	writel(val, ctl);
	ret = readl_poll_timeout_atomic(scp->base + DEW_PWR_ACK_OFF, ack,
					(ack & d->sta_mask) == d->sta_mask,
					POLL_DELAY_US, POLL_TIMEOUT_US);
	if (ret)
		goto err;

	val &= ~PWR_CLK_DIS_BIT;
	writel(val, ctl);
	val &= ~PWR_ISO_BIT;
	writel(val, ctl);
	val |= PWR_RST_B_BIT;
	writel(val, ctl);

	if (d->sram_pdn) {
		val = readl(ctl) & ~d->sram_pdn;
		writel(val, ctl);
		ret = readl_poll_timeout_atomic(ctl, ack,
						(ack & d->sram_ack) == 0,
						POLL_DELAY_US, POLL_TIMEOUT_US);
		if (ret)
			goto err;
	}

	for (i = d->nbp - 1; i >= 0; i--) {
		ret = dew_bp_disable(scp, &d->bp[i]);
		if (ret)
			goto err;
	}
	dev_info(scp->dev, "power on %s ok\n", d->name);
	return 0;
err:
	dev_err(scp->dev, "power on %s failed: %d\n", d->name, ret);
	return ret;
}

static int dew_power_off(struct generic_pm_domain *genpd)
{
	struct dew_domain *pd = container_of(genpd, struct dew_domain, genpd);
	struct dew_scp *scp = pd->scp;
	const struct dew_domain_data *d = pd->d;
	void __iomem *ctl = scp->base + d->ctl_offs;
	u32 val, ack;
	int ret, i;

	for (i = 0; i < d->nbp; i++) {
		ret = dew_bp_enable(scp, &d->bp[i]);
		if (ret)
			goto err;
	}

	if (d->sram_pdn) {
		val = readl(ctl) | d->sram_pdn;
		writel(val, ctl);
		ret = readl_poll_timeout_atomic(ctl, ack,
						(ack & d->sram_ack) == d->sram_ack,
						POLL_DELAY_US, POLL_TIMEOUT_US);
		if (ret)
			goto err;
	}

	val = readl(ctl) | PWR_ISO_BIT;
	writel(val, ctl);
	val &= ~PWR_RST_B_BIT;
	writel(val, ctl);
	val |= PWR_CLK_DIS_BIT;
	writel(val, ctl);
	val &= ~PWR_ON_BIT;
	writel(val, ctl);
	ret = readl_poll_timeout_atomic(scp->base + DEW_STA_OFF, ack,
					!(ack & d->sta_mask),
					POLL_DELAY_US, POLL_TIMEOUT_US);
	if (ret)
		goto err;
	val &= ~PWR_ON_2ND_BIT;
	writel(val, ctl);
	ret = readl_poll_timeout_atomic(scp->base + DEW_PWR_ACK_OFF, ack,
					!(ack & d->sta_mask),
					POLL_DELAY_US, POLL_TIMEOUT_US);
	if (ret)
		goto err;
	dev_info(scp->dev, "power off %s ok\n", d->name);
	return 0;
err:
	dev_err(scp->dev, "power off %s failed: %d\n", d->name, ret);
	return ret;
}

static int dew_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct device_node *np = dev->of_node;
	struct dew_scp *scp;
	struct resource *res;
	int i, ret;

	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res || resource_size(res) < 0x1000)
		return -EINVAL;
	scp = devm_kzalloc(dev, sizeof(*scp), GFP_KERNEL);
	if (!scp)
		return -ENOMEM;
	scp->dev = dev;
	scp->base = devm_ioremap_resource(dev, res);
	if (IS_ERR(scp->base))
		return PTR_ERR(scp->base);
	scp->infracfg = syscon_regmap_lookup_by_phandle(np, "infracfg");
	if (IS_ERR(scp->infracfg))
		scp->infracfg = NULL;
	scp->smi = syscon_regmap_lookup_by_phandle(np, "smi_comm");
	if (IS_ERR(scp->smi))
		scp->smi = NULL;

	for (i = 0; i < PD_NR; i++) {
		const struct dew_domain_data *d = &domain_data[i];
		struct dew_domain *pd;

		pd = devm_kzalloc(dev, sizeof(*pd), GFP_KERNEL);
		if (!pd)
			return -ENOMEM;
		pd->d = d;
		pd->scp = scp;
		pd->genpd.name = d->name;
		pd->genpd.power_on = dew_power_on;
		pd->genpd.power_off = dew_power_off;
		pd->genpd.flags |= GENPD_FLAG_IRQ_SAFE;
		/*
		 * Report every domain as already on: genpd only calls
		 * power_off() for a domain it believes is on, so this keeps
		 * late_init from switching anything off before we trust the
		 * sequence. Consumers can still power_on() explicitly.
		 */
		ret = pm_genpd_init(&pd->genpd, NULL, false);
		if (ret)
			return ret;
		scp->domains[i] = &pd->genpd;
		dev_info(dev, "%s ctl=%#x status=%u\n", d->name, d->ctl_offs,
			 dew_domain_is_on(scp, d));
	}

	scp->pd_data.domains = scp->domains;
	scp->pd_data.num_domains = PD_NR;
	ret = of_genpd_add_provider_onecell(np, &scp->pd_data);
	if (ret)
		return ret;

	for (i = 0; i < ARRAY_SIZE(subdomains); i++) {
		ret = pm_genpd_add_subdomain(scp->domains[subdomains[i].parent],
					     scp->domains[subdomains[i].child]);
		if (ret)
			dev_warn(dev, "subdomain %d->%d: %d\n",
				 subdomains[i].parent, subdomains[i].child, ret);
	}

	/* Domain structures must outlive the module; refuse unload. */
	__module_get(THIS_MODULE);
	dev_info(dev, "registered %d MT6768 power domains (experimental)\n", PD_NR);
	return 0;
}

static const struct of_device_id dew_ids[] = {
	{ .compatible = "mediatek,mt6768-dew-scpsys" },
	/* Stock MT6768 DTS node; no in-tree driver claims this. */
	{ .compatible = "mediatek,mt6768-scpsys" },
	{}
};
MODULE_DEVICE_TABLE(of, dew_ids);

static struct platform_driver dew_driver = {
	.probe = dew_probe,
	.driver = { .name = "dew-scpsys", .of_match_table = dew_ids },
};
module_platform_driver(dew_driver);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Experimental MT6768 power domains");
