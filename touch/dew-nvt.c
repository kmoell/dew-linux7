// SPDX-License-Identifier: GPL-2.0-only
/* NT36528(A) warm handoff only. Protocol: MiCode cc23c641, nt36528_spi.
 * Do not reset the shared panel or write firmware on unidentified modules.
 */
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/spi/spi.h>

#define DEW_PANEL "dsi_panel_p15a_42_02_0a_dsc_vdo"
#define DEW_FW "novatek_ts_tcl_1st_fw.bin"
#define CONTACTS 10
#define REPORT 65
struct dew_nvt {
	struct spi_device *spi;
	struct input_dev *input;
	u8 tx[REPORT + 2], rx[REPORT + 2];
};

static int dew_read(struct dew_nvt *ts, u8 offset, unsigned int len)
{
	struct spi_transfer x = {
		.tx_buf = ts->tx, .rx_buf = ts->rx, .len = len + 2,
	};

	memset(ts->tx, 0, sizeof(ts->tx));
	ts->tx[0] = offset;
	return spi_sync_transfer(ts->spi, &x, 1);
}

static irqreturn_t dew_touch_irq(int irq, void *arg)
{
	struct dew_nvt *ts = arg;
	struct input_dev *in = ts->input;
	const u8 *p = ts->rx + 2;
	u8 sum = 0;
	int i;

	if (dew_read(ts, 0, REPORT))
		return IRQ_HANDLED;
	for (i = 0; i < REPORT; i++)
		sum += p[i];
	if (sum || (p[0] >> 3) == 30)
		return IRQ_HANDLED;
	for (i = 0; i < CONTACTS; i++, p += 6) {
		int id = p[0] >> 3, state = p[0] & 7;
		int x = (p[1] << 4) | (p[3] >> 4);
		int y = (p[2] << 4) | (p[3] & 15);

		if (!id || id > CONTACTS || (state != 1 && state != 2) ||
		    x >= 720 || y >= 1600)
			continue;
		input_mt_slot(in, id - 1);
		input_mt_report_slot_state(in, MT_TOOL_FINGER, true);
		input_report_abs(in, ABS_MT_POSITION_X, x);
		input_report_abs(in, ABS_MT_POSITION_Y, y);
	}
	input_mt_sync_frame(in);
	input_sync(in);
	return IRQ_HANDLED;
}

/* MiCode nt36xxx_fw_update.c: last marked 4 KiB sector contains VER/~VER.
 * Sanity check only; not authentication or a controller download. */
static int dew_image_version(const u8 *data, size_t size)
{
	size_t end;

	if (size != 128 * 1024)
		return -EINVAL;
	for (end = size; end >= 4096; end -= 4096) {
		const u8 *tail = data + end - 3;
		const u8 *ver = data + end - 4096;

		if (memcmp(tail, "NVT", 3) && memcmp(tail, "MOD", 3))
			continue;
		return ver[0] + ver[1] == 255 ? ver[0] : -EBADMSG;
	}
	return -EBADMSG;
}

static int dew_cold_check(struct device *dev)
{
	const struct firmware *fw;
	int ret = request_firmware_direct(&fw, DEW_FW, dev);

	if (ret)
		return dev_err_probe(dev, ret, "%s unavailable at probe\n", DEW_FW);
	ret = dew_image_version(fw->data, fw->size);
	release_firmware(fw);
	if (ret < 0)
		return dev_err_probe(dev, ret, "invalid %s layout\n", DEW_FW);
	dev_info(dev, "%s version 0x%02x (stock 0x0a)\n", DEW_FW, ret);
	return dev_err_probe(dev, -EOPNOTSUPP, "cold firmware upload not implemented\n");
}

static int dew_touch_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct dew_nvt *ts;
	struct input_dev *in;
	struct gpio_desc *gpio;
	const char *args;
	int irq, ret, attempt;

	if (!of_machine_is_compatible("mediatek,MT6768") || (spi->mode & (SPI_CPOL | SPI_CPHA)))
		return -ENODEV;
	/* Same bootargs selector as MiCode: other P15A revisions share CS0. */
	if (!of_chosen || of_property_read_string(of_chosen, "bootargs", &args) ||
	    !strstr(args, DEW_PANEL))
		return -ENODEV;
	ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;
	ts->spi = spi;
	/* Select event page 0x22d00. No flash writes. */
	ts->tx[0] = 0xff;
	ts->tx[1] = 0x04;
	ts->tx[2] = 0x5a;
	ret = spi_write(spi, ts->tx, 3);
	if (ret)
		return ret;
	/* 38 FWINFO bytes after the command and dummy byte. */
	for (attempt = 0; attempt < 4; attempt++) {
		if (attempt)
			msleep(20);
		ret = dew_read(ts, 0x78, 38);
		if (!ret && ts->rx[2] + ts->rx[3] == 255 && ts->rx[4] && ts->rx[5])
			break;
	}
	if (ret)
		return dev_err_probe(dev, ret, "FWINFO SPI read failed\n");
	if (attempt == 4)
		return dew_cold_check(dev);
	if (ts->rx[4] != 18 || ts->rx[5] != 32 || ts->rx[12] != 0)
		return dev_err_probe(dev, -ENODEV, "unexpected Huaxing matrix or keys\n");
	dev_info(dev, "%s: fw=%02x PID=%02x%02x matrix=%ux%u\n",
		 DEW_PANEL, ts->rx[2], ts->rx[37], ts->rx[36], ts->rx[4], ts->rx[5]);
	irq = spi->irq;
	if (irq <= 0) {
		gpio = devm_gpiod_get(dev, "novatek,irq", GPIOD_IN);
		if (IS_ERR(gpio))
			return dev_err_probe(dev, PTR_ERR(gpio), "IRQ GPIO unavailable\n");
		irq = gpiod_to_irq(gpio);
		if (irq < 0)
			return irq;
	}
	in = devm_input_allocate_device(dev);
	if (!in)
		return -ENOMEM;
	ts->input = in;
	in->name = "NVTCapacitiveTouchScreen";
	in->id.bustype = BUS_SPI;
	input_set_abs_params(in, ABS_MT_POSITION_X, 0, 719, 0, 0);
	input_set_abs_params(in, ABS_MT_POSITION_Y, 0, 1599, 0, 0);
	ret = input_mt_init_slots(in, CONTACTS, INPUT_MT_DIRECT | INPUT_MT_DROP_UNUSED);
	if (ret)
		return ret;
	ret = input_register_device(in);
	if (ret)
		return ret;
	return devm_request_threaded_irq(dev, irq, NULL, dew_touch_irq,
			IRQF_ONESHOT | IRQF_TRIGGER_RISING, dev_name(dev), ts);
}

static const struct of_device_id dew_touch_of[] = {
	{ .compatible = "novatek,NVT-ts-spi" }, {}
};
static const struct spi_device_id dew_touch_ids[] = {
	{ "NVT-ts-spi", 0 }, {}
};
static struct spi_driver dew_nvt_driver = {
	.driver = { .name = "dew-nvt", .of_match_table = dew_touch_of },
	.id_table = dew_touch_ids,
	.probe = dew_touch_probe,
};
module_spi_driver(dew_nvt_driver);
MODULE_FIRMWARE(DEW_FW);
MODULE_LICENSE("GPL");
