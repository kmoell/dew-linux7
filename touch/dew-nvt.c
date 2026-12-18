// SPDX-License-Identifier: GPL-2.0-only
/* NT36528A Huaxing updater, reduced from MiCode nt36528_spi (cc23c641).
 * Cold upload is deliberately delayed until Android vendor firmware is mounted.
 * It is attempted only after exact panel, image, FWINFO and geometry checks.
 */
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/unaligned.h>
#include <linux/mutex.h>
#include <linux/workqueue.h>
#include <linux/of.h>
#include <linux/spi/spi.h>

#define DEW_PANEL "dsi_panel_p15a_42_02_0a_dsc_vdo"
#define DEW_FW "novatek_ts_tcl_1st_fw.bin"
#define CONTACTS 10
#define REPORT 65
#define PAGE 0x22d00
#define RESET_REG 0x3f0fe
#define BOOT_READY 0x3f10d
#define ILM_DEST 0x3f128
#define DLM_DEST 0x3f12c
#define ILM_LEN 0x3f118
#define DLM_LEN 0x3f130
#define ILM_GCRC 0x3f100
#define DLM_GCRC 0x3f104
#define ILM_RCRC 0x3f120
#define DLM_RCRC 0x3f124
#define TRANSFER 31744
struct dew_nvt {
	struct spi_device *spi;
	struct input_dev *input;
	u8 tx[TRANSFER + 2], rx[REPORT + 2];
	struct delayed_work fw_work;
	struct mutex lock;
	bool fw_loaded;
};

static int dew_write(struct dew_nvt *ts, const void *buf, size_t len)
{
	return spi_write(ts->spi, buf, len);
}

static int dew_page(struct dew_nvt *ts, u32 addr)
{
	u8 b[3] = { 0xff, addr >> 15, addr >> 7 };
	return dew_write(ts, b, sizeof(b));
}

static int dew_addr_write(struct dew_nvt *ts, u32 addr, u8 val)
{
	u8 b[2] = { addr & 0x7f, val };
	int ret = dew_page(ts, addr);
	return ret ? ret : dew_write(ts, b, sizeof(b));
}

static int dew_read(struct dew_nvt *ts, u8 offset, unsigned int len)
{
	struct spi_transfer x = { .tx_buf = ts->tx, .rx_buf = ts->rx,
		.len = len + 2 };
	memset(ts->tx, 0, len + 2);
	ts->tx[0] = offset & 0x7f;
	return spi_sync_transfer(ts->spi, &x, 1);
}

static int dew_read_at(struct dew_nvt *ts, u32 addr, u8 *out, size_t len)
{
	int ret = dew_page(ts, addr);
	if (ret) return ret;
	if (len + 2 > sizeof(ts->tx) || len + 2 > sizeof(ts->rx)) return -E2BIG;
	ret = dew_read(ts, addr & 0x7f, len);
	if (!ret) memcpy(out, ts->rx + 2, len);
	return ret;
}

static int dew_write_at(struct dew_nvt *ts, u32 addr, const u8 *data, size_t len)
{
	if (len + 1 > sizeof(ts->tx)) return -E2BIG;
	if (dew_page(ts, addr)) return -EIO;
	ts->tx[0] = addr & 0x7f;
	memcpy(ts->tx + 1, data, len);
	return dew_write(ts, ts->tx, len + 1);
}

static int dew_fw_update(struct dew_nvt *ts)
{
	const struct firmware *fw;
	u32 bin, sram, size, pos, end, parts = 0, i;
	u8 info[64], *tmp = ts->tx;
	int ret, tries;
	if (request_firmware(&fw, DEW_FW, &ts->spi->dev)) return -ENOENT;
	if (fw->size != 128 * 1024 || memcmp(fw->data + fw->size - 3, "NVT", 3) &&
	    memcmp(fw->data + fw->size - 3, "MOD", 3)) { ret = -EINVAL; goto out; }
	/* NT36528A uses two ILM/DLM entries plus the 16-byte info table. */
	if (fw->size < 0x40) { ret = -EINVAL; goto out; }
	end = get_unaligned_le32(fw->data);
	if (end < 0x30 || end > fw->size || ((end - 0x30) & 15)) { ret = -EINVAL; goto out; }
	parts = 2 + (end - 0x30) / 16;
	if (parts > 64) { ret = -EINVAL; goto out; }
	ret = dew_addr_write(ts, RESET_REG, 0x69); msleep(5);
	if (ret) goto out;
	ret = dew_addr_write(ts, PAGE | 0x60, 0); if (ret) goto out;
	for (i = 0; i < parts; i++) {
		if (i < 2) { bin=get_unaligned_le32(fw->data+i*12); sram=get_unaligned_le32(fw->data+i*12+4); size=get_unaligned_le32(fw->data+i*12+8); }
		else { pos=0x30+(i-2)*16; sram=get_unaligned_le32(fw->data+pos); size=get_unaligned_le32(fw->data+pos+4); bin=get_unaligned_le32(fw->data+pos+8); }
		if (!size) continue;
		if (bin > fw->size || size > fw->size-bin) { ret=-EINVAL; goto out; }
		while (size) { u32 n=min_t(u32,size,TRANSFER); ret=dew_write_at(ts,sram,fw->data+bin,n); if(ret)goto out; sram+=TRANSFER;bin+=n;size-=n; }
	}
	/* NT36528A non-HW-copy path: boot-ready then controller verifies image. */
	ret = dew_addr_write(ts, BOOT_READY, 1); msleep(5); if (ret) goto out;
	ret = dew_addr_write(ts, BOOT_READY, 0);
	for (tries=0; !ret && tries<50; tries++) { msleep(10); ret=dew_read_at(ts,PAGE|0x60,info,1); if(!ret && info[0]>=0xa0 && info[0]<=0xaf) break; }
	if (tries == 50) ret = -ETIMEDOUT;
	if (!ret) { ret=dew_read_at(ts,PAGE|0x78,info,6); if(ret || info[0]+info[1]!=255 || info[2]!=18 || info[3]!=32) ret=-EBADMSG; }
out:
	release_firmware(fw); return ret;
}

static void dew_fw_work(struct work_struct *work)
{
	struct dew_nvt *ts = container_of(to_delayed_work(work), struct dew_nvt, fw_work);
	mutex_lock(&ts->lock);
	if (!ts->fw_loaded && !dew_fw_update(ts)) { ts->fw_loaded=true; dev_info(&ts->spi->dev,"Huaxing NT36528A firmware loaded\n"); }
	mutex_unlock(&ts->lock);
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
	mutex_init(&ts->lock);
	INIT_DELAYED_WORK(&ts->fw_work, dew_fw_work);
	/* Cold boot may have no valid FWINFO; updater will establish it. */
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
	ret = devm_request_threaded_irq(dev, irq, NULL, dew_touch_irq,
			IRQF_ONESHOT | IRQF_TRIGGER_RISING, dev_name(dev), ts);
	if (!ret) schedule_delayed_work(&ts->fw_work, msecs_to_jiffies(30000));
	return ret;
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
