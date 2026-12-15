# embed experimental providers into the kernel image (modules never reach the device)
set -e
mkdir -p common/drivers/clk/mediatek common/drivers/soc/mediatek
cp clocks/dew-clocks.c clocks/tables.inc clocks/top.inc clocks/provider.inc clocks/mt6768-clk.h common/drivers/clk/mediatek/
cp scpsys/dew-scpsys.c scpsys/mt6768-power.h common/drivers/soc/mediatek/
sed -i 's/^static struct platform_driver dew_driver = {\n.*//' /dev/null
printf '%s\n' 'obj-y += dew-clocks.o' >> common/drivers/clk/mediatek/Makefile
printf '%s\n' 'obj-y += dew-scpsys.o' >> common/drivers/soc/mediatek/Makefile
