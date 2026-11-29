// SPDX-License-Identifier: GPL-2.0
/*
 * Loongson-3 (LoongArch) CPU temperature sensor as a hwmon device.
 *
 * AI Disclosure:
 * - Authorship: AI-generated
 * - Models: claude-opus-5-5 (Anthropic)
 * - Scope: Out-of-tree rewrite of the unmerged "LoongArch: Add CPU HWMon
 *   platform driver" patch, without its automatic poweroff.
 * - References: https://lwn.net/Articles/905092/ and the openEuler OLK-6.6
 *   version listed in README.md.
 */

#include <linux/cpu.h>
#include <linux/err.h>
#include <linux/hwmon.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/smp.h>
#include <linux/topology.h>

#include <asm/loongarch.h>

#define DRV_NAME "cpu_hwmon"

static struct platform_device *pdev;
static struct device *hwmon;
static int nr_packages;

/*
 * The IOCSR is per node, so the read must run on a CPU of the package being
 * measured; reading from the calling CPU would report its own package for
 * every channel.
 */
static void read_temp_on_cpu(void *data)
{
	*(u32 *)data = iocsr_read32(LOONGARCH_IOCSR_CPUTEMP);
}

static int package_cpu(int package)
{
	int cpu;

	for_each_online_cpu(cpu)
		if (topology_physical_package_id(cpu) == package)
			return cpu;
	return -ENODEV;
}

static int cpu_hwmon_read(struct device *dev, enum hwmon_sensor_types type,
			  u32 attr, int channel, long *val)
{
	u32 reg;
	int cpu, ret;

	cpus_read_lock();
	cpu = package_cpu(channel);
	ret = cpu < 0 ? cpu :
		smp_call_function_single(cpu, read_temp_on_cpu, &reg, 1);
	cpus_read_unlock();
	if (ret)
		return ret;

	*val = (s8)(reg & 0xff) * 1000L;
	return 0;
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
