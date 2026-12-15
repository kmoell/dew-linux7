// SPDX-License-Identifier: GPL-2.0
/* Only explicit test DT compatibles. ID zero is SYSPLL, use clk26m directly. */
static DEFINE_SPINLOCK(top_lock);
static const struct mtk_clk_desc top_desc = {
	.min_slots = CLK_TOP_NR_CLK, .shared_io = true,
	.fixed_clks = fixed_clks, .num_fixed_clks = ARRAY_SIZE(fixed_clks),
	.factor_clks = top_divs, .num_factor_clks = ARRAY_SIZE(top_divs),
	.mux_clks = top_muxes, .num_mux_clks = ARRAY_SIZE(top_muxes),
	.composite_clks = top_audmuxes, .num_composite_clks = ARRAY_SIZE(top_audmuxes),
	.clks = top_clks, .num_clks = ARRAY_SIZE(top_clks), .clk_lock = &top_lock,
};

static const struct mtk_clk_desc ifr_desc = {
	.clks = ifr_clks, .num_clks = ARRAY_SIZE(ifr_clks),
	.min_slots = CLK_IFR_NR_CLK,
};
static const struct mtk_clk_desc peri_desc = {
	.clks = peri_clks, .num_clks = ARRAY_SIZE(peri_clks),
	.min_slots = CLK_PERI_NR_CLK,
};
static const struct mtk_clk_desc venc_desc = {
	.clks = venc_clks, .num_clks = ARRAY_SIZE(venc_clks),
	.min_slots = CLK_VENC_NR_CLK,
};
static const struct mtk_clk_desc vdec_desc = {
	.clks = vdec_clks, .num_clks = ARRAY_SIZE(vdec_clks),
	.min_slots = CLK_VDEC_NR_CLK,
};
static const struct mtk_clk_desc cam_desc = {
	.clks = cam_clks, .num_clks = ARRAY_SIZE(cam_clks),
	.min_slots = CLK_CAM_NR_CLK,
};
static const struct mtk_clk_desc img_desc = {
	.clks = img_clks, .num_clks = ARRAY_SIZE(img_clks),
	.min_slots = CLK_IMG_NR_CLK,
};
static const struct mtk_clk_desc audio_desc = {
	.clks = audio_clks, .num_clks = ARRAY_SIZE(audio_clks),
	.min_slots = CLK_AUDIO_NR_CLK,
};
static const struct mtk_clk_desc mm_desc = {
	.clks = mm_clks, .num_clks = ARRAY_SIZE(mm_clks),
	.min_slots = CLK_MM_NR_CLK,
};
static const struct mtk_clk_desc mipi0a_desc = {
	.clks = mipi0a_clks, .num_clks = ARRAY_SIZE(mipi0a_clks),
	.min_slots = CLK_MIPI0A_NR_CLK,
};
static const struct mtk_clk_desc mipi0b_desc = {
	.clks = mipi0b_clks, .num_clks = ARRAY_SIZE(mipi0b_clks),
	.min_slots = CLK_MIPI0B_NR_CLK,
};
static const struct mtk_clk_desc mipi1a_desc = {
	.clks = mipi1a_clks, .num_clks = ARRAY_SIZE(mipi1a_clks),
	.min_slots = CLK_MIPI1A_NR_CLK,
};
static const struct mtk_clk_desc mipi1b_desc = {
	.clks = mipi1b_clks, .num_clks = ARRAY_SIZE(mipi1b_clks),
	.min_slots = CLK_MIPI1B_NR_CLK,
};
static const struct mtk_clk_desc mipi2a_desc = {
	.clks = mipi2a_clks, .num_clks = ARRAY_SIZE(mipi2a_clks),
	.min_slots = CLK_MIPI2A_NR_CLK,
};
static const struct mtk_clk_desc mipi2b_desc = {
	.clks = mipi2b_clks, .num_clks = ARRAY_SIZE(mipi2b_clks),
	.min_slots = CLK_MIPI2B_NR_CLK,
};
static const struct mtk_clk_desc mfgcfg_desc = {
	.clks = mfgcfg_clks, .num_clks = ARRAY_SIZE(mfgcfg_clks),
	.min_slots = CLK_MFGCFG_NR_CLK,
};
static const struct mtk_clk_desc gce_desc = {
	.clks = gce_clks, .num_clks = ARRAY_SIZE(gce_clks),
	.min_slots = CLK_GCE_NR_CLK,
};

static int dew_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct clk_hw_onecell_data *data;
	int ret;

	if (device_get_match_data(dev))
		return mtk_clk_simple_probe(pdev);
	if (!of_device_is_compatible(dev->of_node, "mediatek,mt6768-dew-apmixed") &&
	    !of_device_is_compatible(dev->of_node, "mediatek,apmixed"))
		return -ENODEV;
	data = mtk_alloc_clk_data(CLK_APMIXED_NR_CLK);
	if (!data)
		return -ENOMEM;
	ret = mtk_clk_register_plls(dev, plls, ARRAY_SIZE(plls), data);
	if (ret)
		goto free;
	ret = mtk_clk_register_gates(dev, dev->of_node, apmixed_clks,
				     ARRAY_SIZE(apmixed_clks), data);
	if (ret)
		goto unregister_plls;
	ret = of_clk_add_hw_provider(dev->of_node, of_clk_hw_onecell_get, data);
	if (!ret) {
		platform_set_drvdata(pdev, data);
		return 0;
	}
	mtk_clk_unregister_gates(apmixed_clks, ARRAY_SIZE(apmixed_clks), data);
unregister_plls:
	mtk_clk_unregister_plls(plls, ARRAY_SIZE(plls), data);
free:
	mtk_free_clk_data(data);
	return ret;
}

static void dew_remove(struct platform_device *pdev)
{
	struct clk_hw_onecell_data *data = platform_get_drvdata(pdev);

	if (device_get_match_data(&pdev->dev)) {
		mtk_clk_simple_remove(pdev);
		return;
	}
	of_clk_del_provider(pdev->dev.of_node);
	mtk_clk_unregister_gates(apmixed_clks, ARRAY_SIZE(apmixed_clks), data);
	mtk_clk_unregister_plls(plls, ARRAY_SIZE(plls), data);
	mtk_free_clk_data(data);
}

static const struct of_device_id dew_match[] = {
	{ .compatible = "mediatek,mt6768-dew-topckgen", .data = &top_desc },
	{ .compatible = "mediatek,mt6768-dew-apmixed" },
	{ .compatible = "mediatek,mt6768-dew-ifr", .data = &ifr_desc },
	{ .compatible = "mediatek,mt6768-dew-peri", .data = &peri_desc },
	{ .compatible = "mediatek,mt6768-dew-venc", .data = &venc_desc },
	{ .compatible = "mediatek,mt6768-dew-vdec", .data = &vdec_desc },
	{ .compatible = "mediatek,mt6768-dew-cam", .data = &cam_desc },
	{ .compatible = "mediatek,mt6768-dew-img", .data = &img_desc },
	{ .compatible = "mediatek,mt6768-dew-audio", .data = &audio_desc },
	{ .compatible = "mediatek,mt6768-dew-mm", .data = &mm_desc },
	{ .compatible = "mediatek,mt6768-dew-mipi0a", .data = &mipi0a_desc },
	{ .compatible = "mediatek,mt6768-dew-mipi0b", .data = &mipi0b_desc },
	{ .compatible = "mediatek,mt6768-dew-mipi1a", .data = &mipi1a_desc },
	{ .compatible = "mediatek,mt6768-dew-mipi1b", .data = &mipi1b_desc },
	{ .compatible = "mediatek,mt6768-dew-mipi2a", .data = &mipi2a_desc },
	{ .compatible = "mediatek,mt6768-dew-mipi2b", .data = &mipi2b_desc },
	{ .compatible = "mediatek,mt6768-dew-mfgcfg", .data = &mfgcfg_desc },
	{ .compatible = "mediatek,mt6768-dew-gce", .data = &gce_desc },
	/*
	 * Stock MT6768 DTS node names. These are bound by no other driver in
	 * Android Common (its MediaTek clock drivers use "mediatek,mtXXXX-*"
	 * names), so the experimental tables can attach to the real device
	 * tree instead of private test nodes. Not verified on hardware.
	 */
	{ .compatible = "mediatek,topckgen", .data = &top_desc },
	{ .compatible = "mediatek,apmixed" },
	{ .compatible = "mediatek,infracfg_ao", .data = &ifr_desc },
	{ .compatible = "mediatek,pericfg", .data = &peri_desc },
	{ .compatible = "mediatek,venc_gcon", .data = &venc_desc },
	{ .compatible = "mediatek,vdec_gcon", .data = &vdec_desc },
	{ .compatible = "mediatek,mt6768-camsys", .data = &cam_desc },
	{ .compatible = "mediatek,mt6768-imgsys", .data = &img_desc },
	{ .compatible = "mediatek,audio", .data = &audio_desc },
	{ .compatible = "mediatek,mmsys_config", .data = &mm_desc },
	{ .compatible = "mediatek,mt6768-gceclk", .data = &gce_desc },
	{}
};
static struct platform_driver dew_driver = {
	.driver = { .name = "dew-clocks", .of_match_table = dew_match },
	.probe = dew_probe, .remove = dew_remove,
};
static void __exit dew_exit(void)
{
	platform_driver_unregister(&dew_driver);
}
module_exit(dew_exit);
