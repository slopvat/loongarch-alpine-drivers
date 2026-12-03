// SPDX-License-Identifier: GPL-2.0
/*
 * Fan speed and control for boards that wire their fan headers to the
 * Loongson LS7A bridge's PWM controller: one channel drives each fan and
 * another measures its tachometer signal.
 *
 * Manual control runs the pin from a GPIO line rather than from the PWM
 * unit, because firmware also writes the unit's registers above roughly 40 °C
 * and would keep taking the fan back. "pwmN_enable" is the switch. Writing 1
 * moves the pad to GPIO and pulses the line. Writing 0 hands the pin back so
 * the board's own temperature control works again.
 *
 * AI Disclosure:
 * - Authorship: AI-generated
 * - Models: claude-opus-5-5 (Anthropic), qwen3.8-flash-next
 * - Scope: Written from register measurements on a Loongson 3A6000 board
 *   (XC-LS3A6M, firmware 1203) and the register layout in Linux's
 *   pwm-loongson driver. The pad multiplexer, the GPIO lines behind
 *   "ls7a_gpio" and the carrier limits were measured on the same board.
 * - References: drivers/pwm/pwm-loongson.c in Linux 6.18; Loongson 7A2000
 *   user manual, chapters 4 and 16 (pad multiplexer, GPIO).
 */

#include <linux/acpi.h>
#include <linux/clk.h>
#include <linux/gpio/consumer.h>
#include <linux/gpio/machine.h>
#include <linux/hrtimer.h>
#include <linux/hwmon.h>
#include <linux/io.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>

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

/* The PWM block and the pad multiplexer sit at fixed offsets in the bridge. */
#define PCH_PWM_OFFSET 0xa0000
#define PCH_CHIPCFG 0x10000
#define PAD_REG 0x440
#define MIN_PHASE 1000
#define MIN_CARRIER 100
#define MAX_CARRIER 10000

static int gpio_line[NR_FANS] = { 4, 7 };
module_param_array(gpio_line, int, NULL, 0444);
MODULE_PARM_DESC(gpio_line,
	 "GPIO line each fan's control pin is wired to (4,7)");

static char *gpio_chip = "ls7a_gpio";
module_param(gpio_chip, charp, 0444);
MODULE_PARM_DESC(gpio_chip, "Label of the GPIO chip (ls7a_gpio)");

static int gpio_freq = 5000;
module_param(gpio_freq, int, 0644);
MODULE_PARM_DESC(gpio_freq, "Software PWM carrier, 100-10000 (5000)");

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
	phys_addr_t start;
	unsigned long clk_rate;
};

struct ls7a_gpio {
	struct gpio_desc *desc;
	struct hrtimer timer;
	spinlock_t lock;	/* Guards the fields below */
	bool manual;
	bool running;
	bool owned;
	bool high;
	u8 duty;
};

/*
 * Each channel is its own ACPI device, so the hwmon device is registered
 * once every channel it uses has been probed, under whichever came last.
 */
static struct ls7a_channel channels[NR_CHANNELS];
static struct ls7a_gpio gpios[NR_FANS];
static unsigned int fan_pulses[NR_FANS];
static struct device *hwmon;
static DEFINE_MUTEX(lock);
static void __iomem *pad;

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

/*
 * While a line drives the fan, its duty is whatever was last written, and
 * the unit's registers are firmware's again. Reading them in that state is
 * the only way to see what firmware wants.
 */
static long fan_pwm_or_cached(int fan)
{
	struct ls7a_gpio *g = &gpios[fan];
	unsigned long flags;
	bool live;

	spin_lock_irqsave(&g->lock, flags);
	live = g->running;
	spin_unlock_irqrestore(&g->lock, flags);
	if (live)
		return g->duty;
	return fan_pwm(fan);
}

/*
 * Phases shorter than a microsecond or two are not achievable. The line is
 * on the bridge, behind the same link as the PWM block, and every write to
 * it costs microseconds. Stretching is what happens when asked, which was
 * measured as a duty error of 20 points at 25 kHz, so clamping is what keeps
 * the carrier honest. Up to about 10 kHz the error stays under a tenth of a
 * point.
 */
static enum hrtimer_restart gpio_tick(struct hrtimer *timer)
{
	struct ls7a_gpio *g = container_of(timer, struct ls7a_gpio, timer);
	unsigned int freq = clamp_t(unsigned int, gpio_freq, MIN_CARRIER,
				    MAX_CARRIER);
	u64 period = div_u64(NSEC_PER_SEC, (u64)freq);
	u64 floor = max((u64)MIN_PHASE, period >> 10);
	unsigned long flags;
	u64 on, next;

	spin_lock_irqsave(&g->lock, flags);
	if (!g->running) {
		spin_unlock_irqrestore(&g->lock, flags);
		return HRTIMER_NORESTART;
	}
	if (!g->duty) {
		g->high = false;
		next = period;
	} else if (g->duty >= 255) {
		g->high = true;
		next = period;
	} else {
		on = clamp_val(div64_u64(period * g->duty, 255), floor,
			       period - floor);
		next = g->high ? period - on : on;
		g->high = !g->high;
	}
	gpiod_set_raw_value(g->desc, g->high);
	hrtimer_forward_now(timer, ns_to_ktime(max(next, (u64)MIN_PHASE)));
	spin_unlock_irqrestore(&g->lock, flags);
	return HRTIMER_RESTART;
}

static void gpio_set_duty(int fan, long val)
{
	struct ls7a_gpio *g = &gpios[fan];
	unsigned long flags;

	spin_lock_irqsave(&g->lock, flags);
	g->duty = val;
	spin_unlock_irqrestore(&g->lock, flags);
}

static void gpio_start(int fan)
{
	struct ls7a_gpio *g = &gpios[fan];
	unsigned long flags;
	unsigned int freq = clamp_t(unsigned int, gpio_freq, MIN_CARRIER,
				    MAX_CARRIER);

	spin_lock_irqsave(&g->lock, flags);
	if (!g->running) {
		g->running = true;
		spin_unlock_irqrestore(&g->lock, flags);
		hrtimer_start(&g->timer, ns_to_ktime(NSEC_PER_SEC / freq),
			      HRTIMER_MODE_REL);
		return;
	}
	spin_unlock_irqrestore(&g->lock, flags);
}

/*
 * Stopping the line and switching the pad back is what gives the pin to the
 * PWM unit, and with it whatever firmware drives there.
 */
static void gpio_stop(int fan)
{
	struct ls7a_gpio *g = &gpios[fan];
	unsigned long flags;

	spin_lock_irqsave(&g->lock, flags);
	g->running = false;
	g->high = false;
	spin_unlock_irqrestore(&g->lock, flags);
	hrtimer_cancel(&g->timer);
	if (g->desc)
		gpiod_direction_input(g->desc);
}

/*
 * One mapping for the module's lifetime, so handing a pin back never depends
 * on a mapping that another fan's bookkeeping might have released.
 * Caller holds "lock".
 */
static int pad_map(phys_addr_t start, int ch)
{
	if (pad)
		return 0;
	if (!start)
		return -ENODEV;
	pad = ioremap(start - PCH_PWM_OFFSET - 0x100 * ch + PCH_CHIPCFG +
		      PAD_REG, 4);
	return pad ? 0 : -ENOMEM;
}

static void pad_set(int ch, bool to_unit)
{
	u32 v = readl(pad);

	if (to_unit)
		v |= BIT(ch);
	else
		v &= ~BIT(ch);
	writel(v, pad);
}

static bool pad_is_gpio(int ch)
{
	return !(readl(pad) & BIT(ch));
}

/*
 * Handing back restores the mux whether or not this instance believes it owns
 * the pin, so a channel left muxed by an earlier instance, or by a write that
 * stopped halfway, recovers on the next disable.
 * Caller holds "lock".
 */
static int gpio_take(int fan, bool take)
{
	int ch = pwm_channel[fan];
	struct ls7a_gpio *g = &gpios[fan];
	int ret = pad_map(channels[ch].start, ch);

	if (ret)
		return ret;
	if (!g->desc)
		return -ENODEV;
	if (!take) {
		g->manual = false;
		g->owned = false;
		gpio_stop(fan);
		pad_set(ch, true);
		return 0;
	}
	g->duty = fan_pwm(fan);
	/*
	 * Driven low before the pad switches, so the fan's control input is
	 * never left floating on its way into GPIO mode.
	 */
	gpiod_direction_output_raw(g->desc, 0);
	pad_set(ch, false);
	g->owned = true;
	g->manual = true;
	gpio_start(fan);
	return 0;
}

static struct gpiod_lookup_table fan_gpios = {
	.table = { { }, { } },
};

static int gpio_setup(struct device *dev, int fan, phys_addr_t start)
{
	int ch = pwm_channel[fan];
	struct ls7a_gpio *g = &gpios[fan];
	struct gpio_desc *desc;

	fan_gpios.dev_id = dev_name(dev);
	fan_gpios.table[0] = (struct gpiod_lookup)
		GPIO_LOOKUP(gpio_chip, gpio_line[fan], NULL, GPIO_ACTIVE_HIGH);
	gpiod_add_lookup_table(&fan_gpios);
	desc = devm_gpiod_get(dev, NULL, GPIOD_IN);
	gpiod_remove_lookup_table(&fan_gpios);
	if (IS_ERR(desc))
		return dev_err_probe(dev, PTR_ERR(desc),
				     "no GPIO line %d on %s\n", gpio_line[fan],
				     gpio_chip);
	if (gpiod_cansleep(desc))
		return dev_err_probe(dev, -EINVAL,
				     "GPIO line %d cannot be set from a timer\n",
				     gpio_line[fan]);
	spin_lock_init(&g->lock);
	hrtimer_setup(&g->timer, gpio_tick, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	g->desc = desc;
	/*
	 * A pin left muxed to GPIO by a previous instance of this driver
	 * would keep the fan stuck wherever the line was last driven, and
	 * nothing else would ever give it back.
	 */
	mutex_lock(&lock);
	if (!pad_map(start, ch) && pad_is_gpio(ch)) {
		pr_info(DRV_NAME ": fan%d pin left under GPIO control, handing it back\n",
			fan + 1);
		gpiod_direction_output_raw(desc, 0);
		pad_set(ch, true);
		gpiod_direction_input(desc);
	}
	mutex_unlock(&lock);
	return 0;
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
		if (attr == hwmon_pwm_enable)
			*val = gpios[channel].manual;
		else
			*val = fan_pwm_or_cached(channel);
		return 0;
	default:
		return -EOPNOTSUPP;
	}
}

static int ls7a_fan_write(struct device *dev, enum hwmon_sensor_types type,
			  u32 attr, int channel, long val)
{
	int ret = 0;

	switch (type) {
	case hwmon_fan:
		if (val < 1 || val > 4)
			return -EINVAL;
		fan_pulses[channel] = val;
		return 0;
	case hwmon_pwm:
		if (attr == hwmon_pwm_enable) {
			if (val == 2)
				return -EOPNOTSUPP;
			if (val > 1)
				return -EINVAL;
			mutex_lock(&lock);
			ret = gpio_take(channel, val);
			mutex_unlock(&lock);
			return ret;
		}
		if (val < 0 || val > 255)
			return -EINVAL;
		if (!gpios[channel].manual)
			return -EPERM;
		gpio_set_duty(channel, val);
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
	HWMON_CHANNEL_INFO(pwm,
			   HWMON_PWM_INPUT | HWMON_PWM_ENABLE,
			   HWMON_PWM_INPUT | HWMON_PWM_ENABLE),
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
	struct resource *base;
	void __iomem *base_addr;
	struct clk *clk;
	u64 uid;
	int fan;
	int ret = 0;

	if (!adev || acpi_dev_uid_to_integer(adev, &uid) || uid >= NR_CHANNELS)
		return dev_err_probe(dev, -ENODEV, "unknown PWM channel\n");

	base = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!base)
		return dev_err_probe(dev, -ENODEV, "no register window\n");
	base_addr = devm_ioremap_resource(dev, base);
	if (IS_ERR(base_addr))
		return PTR_ERR(base_addr);

	clk = devm_clk_get_optional_enabled(dev, NULL);
	if (IS_ERR(clk))
		return dev_err_probe(dev, PTR_ERR(clk), "no PWM clock\n");
	if (clk)
		clk_rate = clk_get_rate(clk);
	if (!clk_rate)
		return dev_err_probe(dev, -EINVAL, "PWM clock rate is 0\n");

	for (fan = 0; fan < NR_FANS; fan++)
		if (pwm_channel[fan] == uid) {
			ret = gpio_setup(dev, fan, base->start);
			if (ret)
				return ret;
		}

	mutex_lock(&lock);
	channels[uid].base = base_addr;
	channels[uid].start = base->start;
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
	int fan;

	mutex_lock(&lock);
	for (fan = 0; fan < NR_FANS; fan++)
		if (pwm_channel[fan] == uid && gpios[fan].owned)
			gpio_take(fan, false);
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
	if (gpio_freq < MIN_CARRIER || gpio_freq > MAX_CARRIER) {
		pr_err(DRV_NAME ": gpio_freq must be %u-%u\n", MIN_CARRIER,
		       MAX_CARRIER);
		return -EINVAL;
	}
	for (fan = 0; fan < NR_FANS; fan++) {
		fan_pulses[fan] = pulses;
		spin_lock_init(&gpios[fan].lock);
		if (gpio_line[fan] < 0 || gpio_line[fan] > 31) {
			pr_err(DRV_NAME ": gpio_line must be 0-31\n");
			return -EINVAL;
		}
	}
	return platform_driver_register(&ls7a_fan_driver);
}

static void __exit ls7a_fan_exit(void)
{
	platform_driver_unregister(&ls7a_fan_driver);
	if (pad)
		iounmap(pad);
}

module_init(ls7a_fan_init);
module_exit(ls7a_fan_exit);

MODULE_DESCRIPTION("Loongson LS7A PWM fan speed and control");
MODULE_LICENSE("GPL");
