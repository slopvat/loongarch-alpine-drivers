// SPDX-License-Identifier: GPL-2.0
/*
 * Thermal zone for the temperature sensor inside the Loongson LS7A2000
 * bridge. The sensor's registers sit at offset 0x400 of the bridge's
 * interrupt controller, whose base address the ACPI MADT gives in its
 * Bridge I/O PIC entries; one zone is registered per bridge.
 *
 * AI Disclosure:
 * - Authorship: AI-generated
 * - Models: claude-opus-5-5 (Anthropic)
 * - Scope: Written from chapter 6 of the LS7A2000 user manual; the
 *   conversion of the raw sample was fitted to the bridge's own whole-degree
 *   field on a Loongson 3A6000 board (XC-LS3A6M, firmware 1203).
 * - References: Loongson 7A2000 bridge user manual V1.3, chapter 6.
 */

#include <linux/acpi.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/thermal.h>

#define DRV_NAME "ls7a"
#define MAX_BRIDGES 4

/* Offsets from the sensor block at 0x400 of the interrupt controller. */
#define SENSOR_BASE 0x400
#define SENSOR_SPAN 0x18
#define REG_STATUS_HI 0x14 /* Upper half of the 64-bit status register */

#define STATUS_RAW GENMASK(13, 0)
#define STATUS_OVERFLOW BIT(14)
#define STATUS_VOLTAGE_MODE BIT(16)

struct ls7a_sensor {
	void __iomem *base;
	struct thermal_zone_device *tz;
};

static struct ls7a_sensor sensors[MAX_BRIDGES];
static int nr_sensors;

/*
 * raw * 731 / 16384 is the temperature in kelvins, less exactly 273: the
 * bridge's own whole-degree field (bits 63:56) is this value rounded down
 * for every sample, and the 47/48 and 48/49 degree steps fall on it.
 */
static int ls7a_get_temp(struct thermal_zone_device *tz, int *temp)
{
	struct ls7a_sensor *s = thermal_zone_device_priv(tz);
	u32 status = readl(s->base + REG_STATUS_HI);

	if (status & STATUS_VOLTAGE_MODE)
		return -ENODATA;
	if (status & STATUS_OVERFLOW)
		return -ERANGE;
	*temp = (int)div_u64((u64)(status & STATUS_RAW) * 731000, 16384) -
		273000;
	return 0;
}

static const struct thermal_zone_device_ops ls7a_ops = {
	.get_temp = ls7a_get_temp,
};

static void ls7a_remove_all(void)
{
	while (nr_sensors--) {
		thermal_zone_device_unregister(sensors[nr_sensors].tz);
		iounmap(sensors[nr_sensors].base);
	}
	nr_sensors = 0;
}

static int ls7a_add(u64 pic_base)
{
	struct ls7a_sensor *s = &sensors[nr_sensors];
	int ret;

	s->base = ioremap(pic_base + SENSOR_BASE, SENSOR_SPAN);
	if (!s->base)
		return -ENOMEM;

	s->tz = thermal_tripless_zone_device_register(DRV_NAME, s, &ls7a_ops,
						      NULL);
	if (IS_ERR(s->tz)) {
		ret = PTR_ERR(s->tz);
		iounmap(s->base);
		return ret;
	}
	ret = thermal_zone_device_enable(s->tz);
	if (ret) {
		thermal_zone_device_unregister(s->tz);
		iounmap(s->base);
		return ret;
	}
	nr_sensors++;
	return 0;
}

static int __init ls7a_init(void)
{
	struct acpi_table_header *madt;
	struct acpi_subtable_header *sub;
	u8 *p, *end;
	int ret = 0;

	if (ACPI_FAILURE(acpi_get_table(ACPI_SIG_MADT, 0, &madt)))
		return -ENODEV;

	p = (u8 *)madt + sizeof(struct acpi_table_madt);
	end = (u8 *)madt + madt->length;
	for (; p + sizeof(*sub) <= end && nr_sensors < MAX_BRIDGES;
	     p += sub->length) {
		sub = (struct acpi_subtable_header *)p;
		if (!sub->length)
			break;
		if (sub->type != ACPI_MADT_TYPE_BIO_PIC)
			continue;
		ret = ls7a_add(((struct acpi_madt_bio_pic *)sub)->address);
		if (ret)
			break;
	}
	acpi_put_table(madt);

	if (ret) {
		ls7a_remove_all();
		return ret;
	}
	return nr_sensors ? 0 : -ENODEV;
}

static void __exit ls7a_exit(void)
{
	ls7a_remove_all();
}

module_init(ls7a_init);
module_exit(ls7a_exit);

MODULE_DESCRIPTION("Loongson LS7A2000 bridge temperature sensor");
MODULE_LICENSE("GPL");
