// SPDX-License-Identifier: GPL-2.0
/* Only expose a live, explicitly reserved boot framebuffer. No fallback PA. */
#include <linux/init.h>
#include <linux/module.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/platform_data/simplefb.h>

static int __init dew_fb_init(void)
{
	struct simplefb_platform_data pd = {};
	struct resource res = {};
	struct device_node *fb, *mem;
	u32 lo, hi, size, active, found;
	u64 base, bytes;
	int ret;

	if (!of_machine_is_compatible("mediatek,MT6768") || !of_chosen)
		return 0;
	fb = of_find_compatible_node(NULL, NULL, "simple-framebuffer");
	if (fb) {
		of_node_put(fb);
		return 0;
	}
	/* LK on dew leaves stale atags even when it reserves a different buffer. */
	mem = of_find_node_by_path("/reserved-memory/mblock-17-framebuffer");
	if (mem) {
		struct resource lk = {};

		if (!of_address_to_resource(mem, 0, &lk))
			pr_info("dew-fb: LK reservation %pR (not proof of active scanout)\n", &lk);
		of_node_put(mem);
	}
	if (of_property_read_u32(of_chosen, "atag,videolfb-islcmfound", &found) || found != 1 ||
	    of_property_read_u32(of_chosen, "atag,videolfb-islcm_inited", &active) || active != 1 ||
	    of_property_read_u32(of_chosen, "atag,videolfb-fb_base_l", &lo) ||
	    of_property_read_u32(of_chosen, "atag,videolfb-fb_base_h", &hi) ||
	    of_property_read_u32(of_chosen, "atag,videolfb-vramSize", &size)) {
		pr_info("dew-fb: no confirmed active panel handoff\n");
		return 0;
	}
	base = ((u64)hi << 32) | lo;
	/* Board-specific opt-in. Do not infer pitch or channel order from resolution. */
	mem = of_find_node_by_path("/reserved-memory/boot-framebuffer");
	if (!mem) {
		pr_info("dew-fb: missing boot-framebuffer reservation\n");
		return 0;
	}
	ret = -EINVAL;
	if (!of_device_is_available(mem) || !of_property_read_bool(mem, "no-map") ||
	    of_property_read_bool(mem, "reusable") || of_address_to_resource(mem, 0, &res) ||
	    !base || res.start != base || of_property_read_u32(mem, "width", &pd.width) ||
	    of_property_read_u32(mem, "height", &pd.height) ||
	    of_property_read_u32(mem, "stride", &pd.stride) ||
	    of_property_read_string(mem, "format", &pd.format))
		goto out;
	bytes = (u64)pd.stride * pd.height;
	if (pd.width != 720 || pd.height != 1600 || pd.stride < pd.width * 4 ||
	    pd.stride % 4 || bytes > size || bytes > resource_size(&res) ||
	    (strcmp(pd.format, "x8r8g8b8") && strcmp(pd.format, "x8b8g8r8")))
		goto out;
	res.end = res.start + bytes - 1;
	ret = PTR_ERR_OR_ZERO(platform_device_register_resndata(NULL,
			"simple-framebuffer", PLATFORM_DEVID_NONE, &res, 1,
			&pd, sizeof(pd)));
out:
	of_node_put(mem);
	return ret;
}
device_initcall(dew_fb_init);
