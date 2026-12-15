// SPDX-License-Identifier: GPL-2.0
/*
 * Minimal text output for dew: the bootloader already initialised the panel
 * and left a framebuffer at atag,videolfb-fb_base_l. Register that region as
 * a simple-framebuffer platform device so fbcon can draw into it without any
 * MT6768 DRM support. Falls back to the board default if the property is
 * missing. Panels not initialised by the bootloader stay dark.
 */
#include <linux/init.h>
#include <linux/io.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/platform_data/simplefb.h>

#define DEW_FB_DEFAULT_BASE	0x7e605000ULL
#define DEW_FB_DEFAULT_SIZE	0x017e8000U
#define DEW_FB_WIDTH		720U
#define DEW_FB_HEIGHT		1600U

static int __init dew_fb_init(void)
{
	struct simplefb_platform_data pd = {
		.width = DEW_FB_WIDTH,
		.height = DEW_FB_HEIGHT,
		.stride = DEW_FB_WIDTH * 4,
		.format = "x8r8g8b8",
	};
	struct device_node *chosen;
	struct resource res;
	u32 lo, hi = 0, size = DEW_FB_DEFAULT_SIZE;
	u64 base;

	chosen = of_find_node_by_path("/chosen");
	if (chosen) {
		if (of_property_read_u32(chosen, "atag,videolfb-fb_base_l", &lo))
			lo = (u32)DEW_FB_DEFAULT_BASE;
		of_property_read_u32(chosen, "atag,videolfb-fb_base_h", &hi);
		of_property_read_u32(chosen, "atag,videolfb-vramSize", &size);
		of_node_put(chosen);
	} else {
		lo = (u32)DEW_FB_DEFAULT_BASE;
	}
	base = ((u64)hi << 32) | lo;
	if (!base || size < DEW_FB_WIDTH * DEW_FB_HEIGHT * 4)
		return -ENODEV;

	res.start = base;
	res.end = base + size - 1;
	res.flags = IORESOURCE_MEM;
	pr_info("dew-fb: framebuffer %pa size 0x%x %ux%u\n",
		&res.start, size, pd.width, pd.height);
	return PTR_ERR_OR_ZERO(platform_device_register_resndata(NULL,
			"simple-framebuffer", PLATFORM_DEVID_NONE, &res, 1,
			&pd, sizeof(pd)));
}
device_initcall(dew_fb_init);
