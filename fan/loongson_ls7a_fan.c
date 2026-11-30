// SPDX-License-Identifier: GPL-2.0
/*
 * Fan speed and control for boards that wire their fan headers to the
 * Loongson LS7A bridge's PWM controller: one channel drives each fan and
 * another measures its tachometer signal.
 *
 * AI Disclosure:
 * - Authorship: AI-generated
 * - Models: claude-opus-5-5 (Anthropic)
 * - Scope: Written from register measurements on a Loongson 3A6000 board
 *   (XC-LS3A6M, firmware 1203) and the register layout in Linux's
 *   pwm-loongson driver.
 * - References: drivers/pwm/pwm-loongson.c in Linux 6.18.
 */

#include <linux/acpi.h>
#include <linux/clk.h>
#include <linux/hwmon.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>

#define DRV_NAME "ls7a_fan"
#define NR_CHANNELS 4
#define NR_FANS 2

#define REG_LOW 0x4
#define REG_PERIOD 0x8
#define REG_CTRL 0xc

#define CTRL_EN BIT(0)
#define CTRL_OE BIT(3) /* Set: output disabled */
#define CTRL_RST BIT(7)
#define CTRL_CAPTE BIT(8)

#define DEFAULT_CLOCK 50000000
#define DEFAULT_FREQ 25000

static int pwm_channel[NR_FANS] = { 0, 3 };
module_param_array(pwm_channel, int, NULL, 0444);
MODULE_PARM_DESC(pwm_channel, "PWM channel that drives each fan (0,3)");

static int tach_channel[NR_FANS] = { 1, 2 };
module_param_array(tach_channel, int, NULL, 0444);
MODULE_PARM_DESC(tach_channel, "PWM channel that measures each fan (1,2)");

static int pulses = 2;
module_param(pulses, int, 0444);
MODULE_PARM_DESC(pulses, "Initial tachometer pulses per revolution (2)");

struct ls7a_channel {
	void __iomem *base;
	unsigned long clk_rate;
};

/*
 * Each channel is its own ACPI device, so the hwmon device is registered
 * once every channel it uses has been probed, under whichever came last.
 */
static struct ls7a_channel channels[NR_CHANNELS];
static unsigned int fan_pulses[NR_FANS];
static struct device *hwmon;
static DEFINE_MUTEX(lock);

static u32 chan_read(int ch, unsigned int reg)
{
	return readl(channels[ch].base + reg);
}

static void chan_write(int ch, u32 val, unsigned int reg)
{
	writel(val, channels[ch].base + reg);
}

/*
 * The capture registers hold the last measured period in clock ticks.
 * Whether they clear when pulses stop has not been tested; the fan this
 * was written on never stops.
 */
static long fan_rpm(int fan)
{
	int ch = tach_channel[fan];
	u32 period = chan_read(ch, REG_PERIOD);

	if (!period)
		return 0;
	return div_u64(60ULL * channels[ch].clk_rate,
		       (u64)period * fan_pulses[fan]);
}

/*
 * The low register holds the time the output is off, so the fan's duty
 * cycle is the rest of the period: a smaller value runs the fan faster.
 */
static long fan_pwm(int fan)
{
	int ch = pwm_channel[fan];
	u32 period = chan_read(ch, REG_PERIOD);
	u32 low = chan_read(ch, REG_LOW);

	if (!period)
		return 0;
	low = min(low, period);
	return DIV_ROUND_CLOSEST_ULL((u64)(period - low) * 255, period);
}

static void fan_set_pwm(int fan, long val)
{
	int ch = pwm_channel[fan];
	u32 period = chan_read(ch, REG_PERIOD);
	u32 ctrl = chan_read(ch, REG_CTRL);
	u32 on;

	if (!period) {
		period = channels[ch].clk_rate / DEFAULT_FREQ;
		chan_write(ch, period, REG_PERIOD);
	}
	on = DIV_ROUND_CLOSEST_ULL((u64)val * period, 255);
	chan_write(ch, period - on, REG_LOW);

	if ((ctrl & (CTRL_EN | CTRL_OE | CTRL_RST | CTRL_CAPTE)) != CTRL_EN) {
		ctrl &= ~(CTRL_OE | CTRL_RST | CTRL_CAPTE);
		chan_write(ch, ctrl | CTRL_EN, REG_CTRL);
	}
}

static int ls7a_fan_read(struct device *dev, enum hwmon_sensor_types type,
			 u32 attr, int channel, long *val)
{
	switch (type) {
	case hwmon_fan:
		if (attr == hwmon_fan_input)
			*val = fan_rpm(channel);
		else
			*val = fan_pulses[channel];
		return 0;
	case hwmon_pwm:
		*val = fan_pwm(channel);
		return 0;
	default:
		return -EOPNOTSUPP;
	}
}

static int ls7a_fan_write(struct device *dev, enum hwmon_sensor_types type,
			  u32 attr, int channel, long val)
{
	switch (type) {
	case hwmon_fan:
		if (val < 1 || val > 4)
			return -EINVAL;
		fan_pulses[channel] = val;
		return 0;
	case hwmon_pwm:
		if (val < 0 || val > 255)
			return -EINVAL;
		fan_set_pwm(channel, val);
		return 0;
	default:
		return -EOPNOTSUPP;
	}
}

static umode_t ls7a_fan_is_visible(const void *data,
				   enum hwmon_sensor_types type, u32 attr,
				   int channel)
{
	if (type == hwmon_fan && attr == hwmon_fan_input)
		return 0444;
	return 0644;
}

static const struct hwmon_channel_info *const ls7a_fan_info[] = {
	HWMON_CHANNEL_INFO(fan,
			   HWMON_F_INPUT | HWMON_F_PULSES,
			   HWMON_F_INPUT | HWMON_F_PULSES),
	HWMON_CHANNEL_INFO(pwm, HWMON_PWM_INPUT, HWMON_PWM_INPUT),
	NULL
};

static const struct hwmon_ops ls7a_fan_ops = {
	.is_visible = ls7a_fan_is_visible,
	.read = ls7a_fan_read,
	.write = ls7a_fan_write,
};

static const struct hwmon_chip_info ls7a_fan_chip = {
	.ops = &ls7a_fan_ops,
	.info = ls7a_fan_info,
};

static bool channels_ready(void)
{
	int fan;

	for (fan = 0; fan < NR_FANS; fan++)
		if (!channels[pwm_channel[fan]].base ||
		    !channels[tach_channel[fan]].base)
			return false;
	return true;
}

/*
 * Firmware that does not set a tachometer channel up for measurement gets
 * it set up here, with the output off.
 */
static void setup_tach_channels(void)
{
	int fan, ch;

	for (fan = 0; fan < NR_FANS; fan++) {
		ch = tach_channel[fan];
		if (!(chan_read(ch, REG_CTRL) & CTRL_CAPTE))
			chan_write(ch, CTRL_CAPTE | CTRL_OE, REG_CTRL);
	}
}

static int ls7a_fan_probe(struct platform_device *pdev)
{
	struct acpi_device *adev = ACPI_COMPANION(&pdev->dev);
	struct device *dev = &pdev->dev;
	unsigned long clk_rate = DEFAULT_CLOCK;
	void __iomem *base;
	struct clk *clk;
	u64 uid;
	int ret = 0;

	if (!adev || acpi_dev_uid_to_integer(adev, &uid) || uid >= NR_CHANNELS)
		return dev_err_probe(dev, -ENODEV, "unknown PWM channel\n");

	base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(base))
		return PTR_ERR(base);

	clk = devm_clk_get_optional_enabled(dev, NULL);
	if (IS_ERR(clk))
		return dev_err_probe(dev, PTR_ERR(clk), "no PWM clock\n");
	if (clk)
		clk_rate = clk_get_rate(clk);
	if (!clk_rate)
		return dev_err_probe(dev, -EINVAL, "PWM clock rate is 0\n");

	mutex_lock(&lock);
	channels[uid].base = base;
	channels[uid].clk_rate = clk_rate;
	platform_set_drvdata(pdev, (void *)(uintptr_t)uid);

	if (!hwmon && channels_ready()) {
		setup_tach_channels();
		hwmon = hwmon_device_register_with_info(dev, DRV_NAME, NULL,
							&ls7a_fan_chip, NULL);
		if (IS_ERR(hwmon)) {
			ret = PTR_ERR(hwmon);
			hwmon = NULL;
			channels[uid].base = NULL;
		}
	}
	mutex_unlock(&lock);
	return ret;
}

/*
 * Removing any channel takes the hwmon device away; the fans keep the
 * last duty cycle set.
 */
static void ls7a_fan_remove(struct platform_device *pdev)
{
	int uid = (uintptr_t)platform_get_drvdata(pdev);

	mutex_lock(&lock);
	if (hwmon) {
		hwmon_device_unregister(hwmon);
		hwmon = NULL;
	}
	channels[uid].base = NULL;
	mutex_unlock(&lock);
}

static const struct acpi_device_id ls7a_fan_acpi_ids[] = {
	{ "LOON0006" },
	{ }
};
MODULE_DEVICE_TABLE(acpi, ls7a_fan_acpi_ids);

static struct platform_driver ls7a_fan_driver = {
	.driver = {
		.name = DRV_NAME,
		.acpi_match_table = ls7a_fan_acpi_ids,
	},
	.probe = ls7a_fan_probe,
	.remove = ls7a_fan_remove,
};

static bool valid_channels(void)
{
	unsigned int used = 0;
	int fan, i;
	int chans[2 * NR_FANS];

	for (fan = 0; fan < NR_FANS; fan++) {
		chans[2 * fan] = pwm_channel[fan];
		chans[2 * fan + 1] = tach_channel[fan];
	}
	for (i = 0; i < 2 * NR_FANS; i++) {
		if (chans[i] < 0 || chans[i] >= NR_CHANNELS ||
		    used & BIT(chans[i]))
			return false;
		used |= BIT(chans[i]);
	}
	return true;
}

static int __init ls7a_fan_init(void)
{
	int fan;

	if (!valid_channels()) {
		pr_err(DRV_NAME ": channels must be distinct and 0-3\n");
		return -EINVAL;
	}
	if (pulses < 1 || pulses > 4) {
		pr_err(DRV_NAME ": pulses must be 1-4\n");
		return -EINVAL;
	}
	for (fan = 0; fan < NR_FANS; fan++)
		fan_pulses[fan] = pulses;
	return platform_driver_register(&ls7a_fan_driver);
}

static void __exit ls7a_fan_exit(void)
{
	platform_driver_unregister(&ls7a_fan_driver);
}

module_init(ls7a_fan_init);
module_exit(ls7a_fan_exit);

MODULE_DESCRIPTION("Loongson LS7A PWM fan speed and control");
MODULE_LICENSE("GPL");
