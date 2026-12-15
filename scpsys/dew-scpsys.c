// SPDX-License-Identifier: GPL-2.0
/* MiCode cc23c641b9a489ec9c26c552953d901782b26365, MT6768. Read only. */
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/io.h>
#include "mt6768-power.h"
#define PD(x) MT6768_POWER_DOMAIN_##x
static const struct domain {
	const char *name;
	u32 mask, ctl;
	int parent;
} domains[PD(NR)] = {
	[PD(MD)] = { "md", BIT(0), 0x320, -1 },
	[PD(CONN)] = { "conn", BIT(1), 0x032C, -1 },
	[PD(DPY)] = { "dpy", BIT(2), 0x031C, -1 },
	[PD(DISP)] = { "disp", BIT(5), 0x030C, -1 },
	[PD(MFG)] = { "mfg", BIT(11), 0x0338, PD(MFG_ASYNC) },
	[PD(ISP)] = { "isp", BIT(6), 0x0308, PD(DISP) },
	[PD(IFR)] = { "IFR", BIT(3), 0x0318, -1 },
	[PD(MFG_CORE0)] = { "mfg_core0", BIT(12), 0x034C, PD(MFG) },
	[PD(MFG_CORE1)] = { "mfg_core1", BIT(13), 0x310, PD(MFG) },
	[PD(MFG_ASYNC)] = { "mfg_async", BIT(14), 0x0334, -1 },
	[PD(CAM)] = { "cam", BIT(7), 0x0344, PD(DISP) },
	[PD(VENC)] = { "venc", BIT(9), 0x0304, PD(DISP) },
	[PD(VDEC)] = { "vdec", BIT(8), 0x0370, PD(DISP) },
};

static int dew_probe(struct platform_device *pdev)
{
	struct resource *res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	void __iomem *base;
	u32 a, b;
	int i;

	if (!res || resource_size(res) < 0x1000)
		return -EINVAL;
	base = devm_ioremap_resource(&pdev->dev, res);
	if (IS_ERR(base))
		return PTR_ERR(base);
	a = readl(base + 0x180);
	b = readl(base + 0x184);
	for (i = 0; i < PD(NR); i++) {
		const struct domain *d = &domains[i];

		dev_info(&pdev->dev, "%s parent=%d ctl=%#x status=%u/%u\n",
			 d->name, d->parent, d->ctl, !!(a & d->mask), !!(b & d->mask));
	}
	return 0;
}

static const struct of_device_id dew_ids[] = {
	{ .compatible = "mediatek,mt6768-dew-scpsys-monitor" }, {}
};
MODULE_DEVICE_TABLE(of, dew_ids);
static struct platform_driver dew_monitor = {
	.probe = dew_probe,
	.driver = { .name = "dew-scpsys-monitor", .of_match_table = dew_ids },
};
module_platform_driver(dew_monitor);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Read-only MT6768 power domain snapshot");
