// SPDX-License-Identifier: GPL-2.0
/*
 * Loongson-3 (LoongArch) CPU temperature sensor as a hwmon device.
 *
 * AI Disclosure:
 * - Authorship: AI-generated
 * - Models: claude-opus-5-5 (Anthropic), qwen3.8-flash-next
 * - Scope: Out-of-tree rewrite of the unmerged "LoongArch: Add CPU HWMon
 *   platform driver" patch, without its automatic poweroff, and with its
 *   whole-degree register read replaced by the raw sample register after
 *   measurements showed the whole-degree value resolves only 1 °C and drops
 *   the fraction.
 * - References:
 *   - https://lwn.net/Articles/905092/ and the openEuler OLK-6.6 version
 *     listed in README.md.
 *   - Loongson 3A6000 user book V1.2, whose register manual covers
 *     sections 4.8, 4.13 and 12:
 *     <https://www.loongson.cn/uploads/images/2024072510054986439.Loongson3A6000%20user%20book_V1.2.pdf>
 */

#include <linux/bits.h>
#include <linux/cpu.h>
#include <linux/err.h>
#include <linux/hwmon.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/smp.h>
#include <linux/topology.h>

#include <asm/loongarch.h>

#define DRV_NAME "cpu_hwmon"

/*
 * Temperature sampling register: two raw samples, one per on-die sensor,
 * refreshed 10 to 20 times a second. The whole-degree register at
 * LOONGARCH_IOCSR_CPUTEMP holds the sample named by IOCSR_MISC_FUNC's
 * thsensor_sel field with its fraction dropped, so it reads about half a
 * degree low and cannot show a change smaller than 1 °C, which on this board
 * is also the size of the fan's effect on an idling CPU.
 */
#define IOCSR_THSENS_SAMPLE	0x198
#define THSENS0_OVERFLOW	BIT_ULL(24)
#define THSENS1_OVERFLOW	BIT_ULL(25)
#define THSENS0_OUT_SHIFT	32
#define THSENS1_OUT_SHIFT	48
#define THSENS_OUT_MASK		0xffff
#define THSENS_SEL_SHIFT	56	/* IOCSR_MISC_FUNC[57:56] */
#define THSENS_SEL_MASK		0x3

static struct platform_device *pdev;
static struct device *hwmon;
static int nr_packages;

struct thsens {
	u64 sample;
	u64 misc;
};

/*
 * The IOCSR is per node, so the read must run on a CPU of the package being
 * measured; reading from the calling CPU would report its own package for
 * every channel.
 */
static void read_temp_on_cpu(void *data)
{
	struct thsens *t = data;

	t->sample = iocsr_read64(IOCSR_THSENS_SAMPLE);
	t->misc = iocsr_read64(LOONGARCH_IOCSR_MISC_FUNC);
}

static int package_cpu(int package)
{
	int cpu;

	for_each_online_cpu(cpu)
		if (topology_physical_package_id(cpu) == package)
			return cpu;
	return -ENODEV;
}

/* The sensor's own conversion: degrees C = raw * 820 / 0x4000 - 311. */
static int thsens_millidegrees(const struct thsens *t, long *val)
{
	u64 raw, overflow;

	if ((t->misc >> THSENS_SEL_SHIFT) & THSENS_SEL_MASK) {
		raw = t->sample >> THSENS1_OUT_SHIFT;
		overflow = THSENS1_OVERFLOW;
	} else {
		raw = t->sample >> THSENS0_OUT_SHIFT;
		overflow = THSENS0_OVERFLOW;
	}
	if (t->sample & overflow)
		return -ERANGE;

	*val = (long)div_u64((raw & THSENS_OUT_MASK) * 820000ULL, 16384) -
		311000L;
	return 0;
}

static int cpu_hwmon_read(struct device *dev, enum hwmon_sensor_types type,
			  u32 attr, int channel, long *val)
{
	struct thsens t;
	int cpu, ret;

	cpus_read_lock();
	cpu = package_cpu(channel);
	ret = cpu < 0 ? cpu :
		smp_call_function_single(cpu, read_temp_on_cpu, &t, 1);
	cpus_read_unlock();
	if (ret)
		return ret;

	return thsens_millidegrees(&t, val);
}

static int cpu_hwmon_read_string(struct device *dev,
				 enum hwmon_sensor_types type, u32 attr,
				 int channel, const char **str)
{
	static const char *const labels[] = {
		"Package 0", "Package 1", "Package 2", "Package 3",
		"Package 4", "Package 5", "Package 6", "Package 7",
	};

	*str = labels[channel];
	return 0;
}

static umode_t cpu_hwmon_is_visible(const void *data,
				    enum hwmon_sensor_types type, u32 attr,
				    int channel)
{
	return channel < nr_packages ? 0444 : 0;
}

static const struct hwmon_channel_info *const cpu_hwmon_info[] = {
	HWMON_CHANNEL_INFO(temp,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL),
	NULL
};

static const struct hwmon_ops cpu_hwmon_ops = {
	.is_visible = cpu_hwmon_is_visible,
	.read = cpu_hwmon_read,
	.read_string = cpu_hwmon_read_string,
};

static const struct hwmon_chip_info cpu_hwmon_chip = {
	.ops = &cpu_hwmon_ops,
	.info = cpu_hwmon_info,
};

static int __init cpu_hwmon_init(void)
{
	int cpu;

	for_each_possible_cpu(cpu)
		nr_packages = max(nr_packages,
				  topology_physical_package_id(cpu) + 1);
	nr_packages = clamp(nr_packages, 1, 8);

	pdev = platform_device_register_simple(DRV_NAME, PLATFORM_DEVID_NONE,
					       NULL, 0);
	if (IS_ERR(pdev))
		return PTR_ERR(pdev);

	/* No driver binds to pdev, so devm resources would not be released. */
	hwmon = hwmon_device_register_with_info(&pdev->dev, DRV_NAME, NULL,
						&cpu_hwmon_chip, NULL);
	if (IS_ERR(hwmon)) {
		platform_device_unregister(pdev);
		return PTR_ERR(hwmon);
	}
	return 0;
}

static void __exit cpu_hwmon_exit(void)
{
	hwmon_device_unregister(hwmon);
	platform_device_unregister(pdev);
}

module_init(cpu_hwmon_init);
module_exit(cpu_hwmon_exit);

MODULE_DESCRIPTION("Loongson-3 LoongArch CPU temperature hwmon driver");
MODULE_LICENSE("GPL");
