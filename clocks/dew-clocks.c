// SPDX-License-Identifier: GPL-2.0
#include <linux/bitmap.h>
#include <linux/clk-provider.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include "clk-mtk.h"
#include "clk-gate.h"
#include "clk-pll.h"
#include "mt6768-clk.h"
#include "tables.inc"
#include "clk-mux.h"
#include "top.inc"

#include <linux/property.h>
#include "provider.inc"
struct dew_bank {
	const char *name;
	const struct mtk_gate *gates;
	unsigned int count, slots;
};
#define BANK(n, id) { #n, n##_clks, ARRAY_SIZE(n##_clks), CLK_##id##_NR_CLK }
static const struct dew_bank banks[] = {
	BANK(ifr, IFR), BANK(peri, PERI), BANK(venc, VENC), BANK(vdec, VDEC),
	BANK(cam, CAM), BANK(img, IMG), BANK(audio, AUDIO), BANK(mm, MM),
	BANK(mipi0a, MIPI0A), BANK(mipi0b, MIPI0B), BANK(mipi1a, MIPI1A),
	BANK(mipi1b, MIPI1B), BANK(mipi2a, MIPI2A), BANK(mipi2b, MIPI2B),
	BANK(mfgcfg, MFGCFG), BANK(gce, GCE), BANK(apmixed, APMIXED),
};

static int __init dew_validate(void)
{
	unsigned int i, j;
	DECLARE_BITMAP(ids, CLK_TOP_NR_CLK);

	bitmap_zero(ids, CLK_TOP_NR_CLK);
#define CHECK_TOP(arr) do { \
	for (j = 0; j < ARRAY_SIZE(arr); j++) { \
		unsigned int id = (arr)[j].id; \
		if (id >= CLK_TOP_NR_CLK || test_and_set_bit(id, ids)) \
			return -EINVAL; \
	} \
} while (0)
	CHECK_TOP(fixed_clks);
	CHECK_TOP(top_divs);
	CHECK_TOP(top_muxes);
	CHECK_TOP(top_audmuxes);
	CHECK_TOP(top_clks);
#undef CHECK_TOP

	for (i = 0; i < ARRAY_SIZE(banks); i++) {
		const struct dew_bank *b = &banks[i];

		if (b->slots > CLK_IFR_NR_CLK)
			return -EINVAL;
		bitmap_zero(ids, CLK_IFR_NR_CLK);
		if (b->gates == apmixed_clks) {
			for (j = 0; j < ARRAY_SIZE(plls); j++)
				if ((unsigned int)plls[j].id >= b->slots ||
				    test_and_set_bit(plls[j].id, ids))
					return -EINVAL;
		}
		for (j = 0; j < b->count; j++) {
			const struct mtk_gate *g = &b->gates[j];

			if ((unsigned int)g->id >= b->slots || (unsigned int)g->shift >= 32 ||
			    test_and_set_bit(g->id, ids))
				return -EINVAL;
		}
	}
	return platform_driver_register(&dew_driver);
}
module_init(dew_validate);
MODULE_DESCRIPTION("MT6768 experimental clock providers");
MODULE_LICENSE("GPL");
