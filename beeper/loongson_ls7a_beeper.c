// SPDX-License-Identifier: GPL-2.0
/*
 * PC speaker for Loongson LS7A boards whose buzzer hangs off a bridge GPIO
 * line. Loongson's board conventions put a passive, active-low buzzer on
 * LS7A GPIO0, so tones are made by toggling that line from a high-resolution
 * timer. The device registers as "pcspkr" with the input events of the x86
 * PC speaker, so console bells, beep(1) and udev's "event-spkr" link work
 * unchanged.
 *
 * AI Disclosure:
 * - Authorship: AI-generated
 * - Models: claude-opus-5-5 (Anthropic)
 * - Scope: Written from the GPIO conventions in Loongson's unified system
 *   architecture specification and tested on a Loongson 3A6000 board
 *   (XC-LS3A6M, firmware 1203).
 * - References: Loongson CPU unified system architecture specification
 *   V4.3, section 6 (LS7A2000); drivers/input/misc/pcspkr.c in Linux.
 */

#include <linux/gpio/consumer.h>
#include <linux/gpio/machine.h>
#include <linux/hrtimer.h>
#include <linux/input.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/spinlock.h>

#define DRV_NAME "pcspkr"
#define BELL_FREQ 1000
#define MIN_FREQ 20
#define MAX_FREQ 20000

static char *gpio_chip = "ls7a_gpio";
module_param(gpio_chip, charp, 0444);
MODULE_PARM_DESC(gpio_chip, "Label of the GPIO chip (ls7a_gpio)");

static unsigned int gpio_line;
module_param(gpio_line, uint, 0444);
MODULE_PARM_DESC(gpio_line, "GPIO line of the buzzer (0)");

struct beeper {
	struct gpio_desc *gpio;
	struct hrtimer timer;
	spinlock_t lock;	/* Guards the fields below */
	ktime_t half_period;
	bool running;
	bool level;
};

/*
 * The line idles low, where the firmware leaves it; a passive buzzer is
 * silent at either steady level.
 */
static enum hrtimer_restart beeper_tick(struct hrtimer *timer)
{
	struct beeper *b = container_of(timer, struct beeper, timer);
	enum hrtimer_restart ret = HRTIMER_NORESTART;
	unsigned long flags;

	spin_lock_irqsave(&b->lock, flags);
	if (b->running) {
		b->level = !b->level;
		hrtimer_forward_now(timer, b->half_period);
		ret = HRTIMER_RESTART;
	} else {
		b->level = false;
	}
	gpiod_set_raw_value(b->gpio, b->level);
	spin_unlock_irqrestore(&b->lock, flags);
	return ret;
}

static int beeper_event(struct input_dev *dev, unsigned int type,
			unsigned int code, int value)
{
	struct beeper *b = input_get_drvdata(dev);
	unsigned long flags;
	bool start;

	if (type != EV_SND)
		return -EINVAL;
	switch (code) {
	case SND_BELL:
		if (value)
			value = BELL_FREQ;
		break;
	case SND_TONE:
		break;
	default:
		return -EINVAL;
	}

	spin_lock_irqsave(&b->lock, flags);
	if (value >= MIN_FREQ && value <= MAX_FREQ) {
		b->half_period = ns_to_ktime(NSEC_PER_SEC / (2 * value));
		start = !b->running;
		b->running = true;
		if (start)
			hrtimer_start(&b->timer, b->half_period,
				      HRTIMER_MODE_REL);
	} else {
		b->running = false;
	}
	spin_unlock_irqrestore(&b->lock, flags);
	return 0;
}

static void beeper_stop(void *data)
{
	struct beeper *b = data;
	unsigned long flags;

	spin_lock_irqsave(&b->lock, flags);
	b->running = false;
	spin_unlock_irqrestore(&b->lock, flags);
	hrtimer_cancel(&b->timer);
	b->level = false;
	gpiod_set_raw_value(b->gpio, 0);
}

static struct gpiod_lookup_table beeper_gpios = {
	.dev_id = DRV_NAME,
	.table = {
		{ },	/* Filled in from the module parameters */
		{ },
	},
};

static int beeper_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct input_dev *input;
	struct beeper *b;
	int ret;

	b = devm_kzalloc(dev, sizeof(*b), GFP_KERNEL);
	if (!b)
		return -ENOMEM;
	spin_lock_init(&b->lock);
	hrtimer_setup(&b->timer, beeper_tick, CLOCK_MONOTONIC,
		      HRTIMER_MODE_REL);

	b->gpio = devm_gpiod_get(dev, NULL, GPIOD_OUT_LOW);
	if (IS_ERR(b->gpio))
		return dev_err_probe(dev, PTR_ERR(b->gpio),
				     "no GPIO line %u on %s\n", gpio_line,
				     gpio_chip);
	if (gpiod_cansleep(b->gpio))
		return dev_err_probe(dev, -EINVAL,
				     "GPIO line can't be set from a timer\n");

	/*
	 * Managed resources are released in reverse, so this runs after the
	 * input device is gone and no event can restart the timer.
	 */
	ret = devm_add_action_or_reset(dev, beeper_stop, b);
	if (ret)
		return ret;

	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	input->name = "PC Speaker";
	input->phys = "ls7a-gpio/input0";
	input->id.bustype = BUS_HOST;
	input->id.vendor = 0x001f;
	input->id.product = 0x0001;
	input->id.version = 0x0100;
	input->evbit[0] = BIT_MASK(EV_SND);
	input->sndbit[0] = BIT_MASK(SND_BELL) | BIT_MASK(SND_TONE);
	input->event = beeper_event;
	input_set_drvdata(input, b);

	ret = input_register_device(input);
	if (ret)
		return ret;
	platform_set_drvdata(pdev, b);
	return 0;
}

static void beeper_shutdown(struct platform_device *pdev)
{
	beeper_stop(platform_get_drvdata(pdev));
}

static struct platform_driver beeper_driver = {
	.driver = {
		.name = DRV_NAME,
	},
	.probe = beeper_probe,
	.shutdown = beeper_shutdown,
};

static struct platform_device *beeper_device;

static int __init beeper_init(void)
{
	int ret;

	beeper_gpios.table[0] = (struct gpiod_lookup)
		GPIO_LOOKUP(gpio_chip, gpio_line, NULL, GPIO_ACTIVE_HIGH);
	gpiod_add_lookup_table(&beeper_gpios);

	ret = platform_driver_register(&beeper_driver);
	if (ret)
		goto err_table;

	beeper_device = platform_device_register_simple(DRV_NAME,
							PLATFORM_DEVID_NONE,
							NULL, 0);
	if (IS_ERR(beeper_device)) {
		ret = PTR_ERR(beeper_device);
		goto err_driver;
	}
	return 0;

err_driver:
	platform_driver_unregister(&beeper_driver);
err_table:
	gpiod_remove_lookup_table(&beeper_gpios);
	return ret;
}

static void __exit beeper_exit(void)
{
	platform_device_unregister(beeper_device);
	platform_driver_unregister(&beeper_driver);
	gpiod_remove_lookup_table(&beeper_gpios);
}

module_init(beeper_init);
module_exit(beeper_exit);

MODULE_DESCRIPTION("PC speaker on a Loongson LS7A GPIO buzzer");
MODULE_LICENSE("GPL");
