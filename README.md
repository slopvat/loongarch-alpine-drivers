loongarch-drivers
=================

This repository provides out-of-tree Linux kernel modules for Loongson-3
LoongArch processors (3A5000, 3A6000 and relatives). Each module lives in its
own folder and is built separately:

- **hwmon/:** "loongson_cpu_hwmon" exposes the CPU temperature sensor as a
  hwmon device so that "/sys/class/hwmon" and _sensors(1)_ work on boards
  whose firmware provides no ACPI thermal zone.
- **cpufreq/:** "loongson3_cpufreq_smc0" is a CPU frequency scaling driver for
  firmware with the older SMC interface on which Linux's own
  "loongson3_cpufreq" fails.
- **fan/:** "loongson_ls7a_fan" reports fan speeds and sets fan duty cycles on
  boards that wire their fan headers to the LS7A bridge's PWM controller.
- **beeper/:** "loongson_ls7a_beeper" plays the PC speaker's bells and tones
  on the board buzzer that LS7A boards wire to a bridge GPIO line.
- **thermal/:** "loongson_ls7a_thermal" reports the temperature of the
  LS7A2000 bridge as a thermal zone.
- **flash/:** "loongson_ls7a_flash" exposes the LS7A bridge's board-data SPI
  flash as a raw, read-only file.

**AI Disclosure:**
- **Authorship:** AI-generated
- **Models:** claude-opus-5-5 (Anthropic), qwen3.8-flash-next
- **Scope:** AI wrote the drivers, build files and this README from
  investigation notes the user supplied, and built and tested the modules on a
  3A6000 machine. The cpufreq driver is Linux's loongson3_cpufreq with Yao Zi's
  patch merged in and AI-written fixes. The fan driver was written from
  register measurements on the same machine. The sensor registers described
  under "CPU Temperature" and "Fans" came from the manuals listed below, read
  against measurements taken on that machine. The firmware's fan control, the
  pad-mux handoff and the software-PWM figures under "Fans" are measurements AI
  took on that machine, and the fan driver's GPIO control was written from
  them. The GPIO hand-back was rewritten after a fan was found stuck at full
  speed on a channel the driver reported as free.
- **References:**
  - "LoongArch: Add CPU HWMon platform driver" v2:
    <https://lwn.net/Articles/905092/>
  - openEuler OLK-6.6 version of the patch:
    <https://mailweb.openeuler.org/archives/list/kernel@openeuler.org/thread/5OIIPSMNJ7RAGTSEEW7EO4H4XPSFCC3F/>
  - akms: <https://github.com/jirutka/akms>
  - "cpufreq: loongson3: Support older SMC firmware" v1:
    <https://patchew.org/linux/20250623123321.5622-1-ziyao@disroot.org>
  - Loongson's old ACPI cpufreq driver (openEuler OLK-5.10), for the SMC-0
    request layout:
    <https://github.com/openeuler-mirror/kernel/blob/OLK-5.10/drivers/cpufreq/loongson3-acpi-cpufreq.c>
  - Loongson CPU unified system architecture specification V4.3, for the
    buzzer GPIO and board-data flash: <https://www.loongson.cn/uploads/images/2026011515231314718.龙芯%20CPU%20统一系统架构规范(适用于%20LA%20架构通用%20PC、服务器系列)V4.3.pdf>
  - Loongson 7A2000 bridge user manual V1.3, for the temperature sensor
    in chapter 6:
    <https://www.loongson.cn/uploads/images/2026072209584421844.龙芯7A2000独显桥片用户手册_V1.3.pdf>
  - Loongson 3A6000 user book V1.2, whose register manual covers
    temperature sampling at 0x198, the sensor select at 0x420, the thermal
    interrupts and the automatic downclocking:
    <https://www.loongson.cn/uploads/images/2024072510054986439.Loongson3A6000%20user%20book_V1.2.pdf>
  - Loongson 3A6000 data book V1.5, for TDP 60 W and Tj 85 °C:
    <https://www.loongson.cn/uploads/images/2025093014105554649.Loongson3A6000%20data%20book_V1.5.pdf>
  - Loongson 7A2000 bridge data manual V1.3, for the PWM block's features
    and pin muxing:
    <https://www.loongson.cn/uploads/images/2026072209592268606.龙芯7A2000独显桥片数据手册_V1.3.pdf>
  - XC LS3A6M board spec, for the two 4-pin fan headers with FAN_CTL1 and
    FAN_TAC1 on each:
    <https://ideafix.su/stuff/loongson/xc-ls3a6m-a/xc-ls3a6m-a-sales-kit1.pdf>

Building and Installing
-----------------------

Each folder has a Makefile for building against installed kernel headers and
an AKMBUILD recipe for [akms][akms] (Alpine Kernel Module Support), which
rebuilds the module whenever a new kernel is installed. The Makefile at the top
of the repository drives all of them.

On Alpine Linux, install the kernel headers and akms ("linux-lts-dev" for the
"lts" kernel), then run `make install` as root. It copies each module's sources
into "/usr/src" under the name and version its AKMBUILD gives, has akms build
and install them, installs the configuration files described below and loads
the modules in place of whatever versions were loaded. Running it again after
editing the sources rebuilds and reloads them.

    $ apk add akms linux-lts-dev
    $ make install

On other distributions, build the modules against the running kernel's headers
with `make` and load them by hand. Set "KERNEL_DIR" to build against another
kernel tree.

    $ make
    $ insmod hwmon/loongson_cpu_hwmon.ko

The modules are unsigned, so loading one taints the kernel ("module
verification failed"). Alpine kernels don't enforce signatures.

### Makefile Targets ###

- **all:** Build every module in its folder. This is the default target.
- **hwmon, cpufreq, fan, beeper, thermal, flash:** Build one module.
- **clean:** Remove the build artifacts from every folder.
- **install:** Run "install-hwmon", "install-cpufreq", "install-fan",
  "install-beeper", "install-thermal" and "install-flash".
- **install-hwmon, install-cpufreq, install-fan, install-beeper,
  install-thermal, install-flash:** Install one module with akms along with its
  configuration files, then load it.
- **uninstall:** Run "uninstall-hwmon", "uninstall-cpufreq", "uninstall-fan",
  "uninstall-beeper", "uninstall-thermal" and "uninstall-flash".
- **uninstall-hwmon, uninstall-cpufreq, uninstall-fan, uninstall-beeper,
  uninstall-thermal, uninstall-flash:** Unload one module, then remove it and
  its configuration files. "uninstall-cpufreq" loads the stock
  "loongson3_cpufreq" again and leaves the OpenRC "local" service in the
  default runlevel. "uninstall-fan" loads "pwm_loongson" again.

The install locations can be changed with "SRC_DIR" (default "/usr/src"),
"MODULES_LOAD_DIR" ("/etc/modules-load.d"), "MODPROBE_DIR" ("/etc/modprobe.d")
and "LOCAL_DIR" ("/etc/local.d").

  [akms]: https://github.com/jirutka/akms

CPU Temperature (hwmon/)
------------------------

The driver reads the temperature sampling register (IOCSR offset 0x198) on a
CPU of each package and reports it as "tempN_input" with a "Package N" label.
That register holds a raw sample from each of the CPU's two on-die sensors,
sampled 10 to 20 times a second, and the conversion the manual gives for it
("degrees Celsius = raw * 820 / 0x4000 - 311") resolves 0.05 °C. The
whole-degree register at IOCSR 0x428, which the unmerged upstream patch reads,
holds the sample named by the "thsensor_sel" field of IOCSR 0x420 with its
fraction dropped: across 4,248 samples on a 3A6000 it equalled the floor of
that conversion every single time, so it reads about half a degree low and
nothing smaller than a full degree shows up in it. The driver follows
"thsensor_sel" so that it reports the same sensor the chip's own high
temperature logic watches, and returns "-ERANGE" when the sample's overflow
bit is set. The hwmon device is named "cpu_hwmon", the name used by the
unmerged upstream patch it is based on ("LoongArch: Add CPU HWMon platform
driver" by Huacai Chen, 2022, later carried in openEuler's OLK-6.6 kernel).
Unlike that patch, it never powers the machine off; it only reports.

Mainline Linux has no driver for this sensor. The upstream patch was turned
down because the ACPI thermal zone was meant to cover it, but some boards (e.g.
the Loongson 3A6000 CoreBoard XC LS3A6M) ship firmware without one.

**Files:**
- **loongson_cpu_hwmon.c:** The driver.
- **Makefile, AKMBUILD:** Build file and akms recipe.
- **loongson-cpu-hwmon.conf:** Loads the module at boot when installed in
  "/etc/modules-load.d". Nothing references the device the module creates, so
  it is never loaded on demand.

**Installation:**

    $ make install-hwmon
    ...
    $ sensors
    cpu_hwmon-isa-0000
    Adapter: ISA adapter
    Package 0:    +37.0°C

On a 3A6000 (one package) under Alpine's 6.18 kernel the CPU sat between 32.7
and 36.3 °C at idle, where its cores rest at 312 MHz, and reached 49 °C after
ten minutes of load on all 8 CPUs at 2.5 GHz with the fan at full duty and
64 °C with the same load at the fan's minimum. Both on-die sensors agree to
within 0.4 °C and all 8 CPUs return the identical sample, so there is one
reading per package and none per core. Nothing here has been compared against
a temperature shown by the firmware setup screen.

An idling CPU gives the cooler so little heat that the fan moves its
temperature by only about 2.9 °C: after five minutes at each setting the
package held 36.0 °C at duty 0, where the fan sits at its minimum speed, and
33.1 °C at duty 255. Through IOCSR 0x428 that difference is one or two counts
of a register that also jumps by one degree at random, which is how a fan set
to full speed comes to look like it is doing nothing.

CPU Frequency Scaling (cpufreq/)
--------------------------------

Linux's "loongson3_cpufreq" fails on firmware whose SMC (the mailbox at IOCSR
0x51c that the firmware answers) implements the older interface:
"CMD_GET_VERSION" returns 0, the probe takes that as "no SMC" and logs "probe
with driver loongson3_cpufreq failed with error -1". This firmware has no
commands to read the frequency table or the current level. It only takes a
level to set (0x21) and reports the range of levels (0x22).

"loongson3_cpufreq_smc0.c" is Linux 6.18.65's driver with Yao Zi's unmerged
"cpufreq: loongson3: Support older SMC firmware" (v1, June 2025) merged in,
plus fixes:

- **Request layout:** The firmware reads the CPU ID from bits 0-3 and the level
  from bits 4-7, as Loongson's old ACPI cpufreq driver writes them. The patch
  was written when the message's "id" field was 4 bits wide. Since 6.18 widened
  it to 8 bits, the patch's level lands in bits 8-11 where the firmware ignores
  it; every request is acknowledged, and nothing changes.
- **CPU ID:** The ID is the physical CPU (thread) number from
  "cpu_logical_map". Both threads of a core change together.
- **Level list:** The "smc0_levels" parameter limits the table to the levels
  the firmware runs at the speed the driver assumes (the clock times 1/8 per
  step below the fastest level).
- **Module name:** The module is named "loongson3_cpufreq_smc0" so that it can
  be built out of tree. The stock "loongson3_cpufreq" binds the same device and
  must be blacklisted.

These are the speeds measured on a 3A6000 (firmware 1203, levels 3 to 10
reported) with a dependent-add loop as a fraction of full speed:

    Level       3     4     5     6     7     8     9     10
    --------    ---   ---   ---   ---   ---   ---   ---   ---
    Expected    8/8   7/8   6/8   5/8   4/8   3/8   2/8   1/8
    Measured    8/8   7/8   6/8   5/8   8/8   7/8   1/8   1/8

With `smc0_levels=3,4,5,6,10`, the table is 2500, 2187.5, 1875, 1562.5 and
312.5 MHz, and every entry measured at its stated speed on all 8 CPUs. Under
schedutil, 8 processes hashing a 64 MiB file in bursts for 4 minutes (2,202
hashes while the cores moved between levels) produced no wrong checksum and no
kernel messages. To find the levels another firmware honors, set each level in
turn with the userspace governor, and time a fixed loop on that CPU.

**Files:**
- **loongson3_cpufreq_smc0.c:** The driver.
- **Makefile, AKMBUILD:** Build file and akms recipe.
- **loongson3-cpufreq-smc0.conf:** Blacklists the stock driver and sets the
  level list measured above when installed in "/etc/modprobe.d".
- **cpufreq-governor.start:** Switches every policy to schedutil at boot when
  installed in "/etc/local.d" with the OpenRC "local" service in the default
  runlevel. Alpine's kernel defaults to the performance governor, which never
  lowers the clock.

**Installation:**

"install-cpufreq" also adds the OpenRC "local" service to the default runlevel
so that the governor script runs at boot, unloads the stock
"loongson3_cpufreq" and runs the governor script once.

    $ make install-cpufreq
    ...
    $ cat /sys/devices/system/cpu/cpufreq/policy0/scaling_driver
    loongson3

### Reading and Setting the Frequency ###

The driver creates one cpufreq policy per core in
"/sys/devices/system/cpu/cpufreq": "policy0" covers CPUs 0 and 1, "policy2"
CPUs 2 and 3, and so on ("related_cpus" in each lists them). Frequencies are in
kHz, and the commands below are run as root.

The firmware has no command that reports the current level, so
"scaling_cur_freq" is the frequency the driver last set, not a measurement, and
there is no "cpuinfo_cur_freq".

    $ cd /sys/devices/system/cpu/cpufreq
    $ grep . policy*/scaling_governor policy*/scaling_cur_freq
    policy0/scaling_governor:schedutil
    policy2/scaling_governor:schedutil
    policy4/scaling_governor:schedutil
    policy6/scaling_governor:schedutil
    policy0/scaling_cur_freq:312500
    policy2/scaling_cur_freq:312500
    policy4/scaling_cur_freq:312500
    policy6/scaling_cur_freq:312500
    $ cat policy0/scaling_available_frequencies
    2500000 2187500 1875000 1562500 312500

A governor is chosen per policy. Schedutil and performance are built into
Alpine's kernel; ondemand, conservative, powersave and userspace are modules
that load when selected.

    $ for p in /sys/devices/system/cpu/cpufreq/policy*; do
    >     echo schedutil > "$p/scaling_governor"
    > done

The range a governor may use is capped with "scaling_max_freq" and
"scaling_min_freq". A value between table entries is rounded down to one. This
limits every core to 1875 MHz:

    $ for p in /sys/devices/system/cpu/cpufreq/policy*; do
    >     echo 1875000 > "$p/scaling_max_freq"
    > done

To pin a core at one frequency, give its policy the userspace governor, and
write the frequency to "scaling_setspeed". This sets CPUs 2 and 3 to 1562.5
MHz:

    $ cd /sys/devices/system/cpu/cpufreq/policy2
    $ echo userspace > scaling_governor
    $ echo 1562500 > scaling_setspeed
    $ cat scaling_cur_freq
    1562500

None of these settings survive a reboot. To keep one, add it to
"/etc/local.d/cpufreq-governor.start".

Fans (fan/)
-----------

The LS7A bridge has four PWM channels (ACPI devices "LOON0006" with "_UID" 0
to 3). On the Loongson 3A6000 CoreBoard XC LS3A6M, the firmware sets channels 0
and 3 up as 25 kHz outputs and channels 1 and 2 to measure an input period,
which is how the board's two fan headers are wired: one channel drives a fan's
PWM pin and another measures its tachometer signal. Linux's "pwm-loongson"
binds the channels as generic PWM outputs, which can't read a fan's speed and
never changes a duty cycle. "loongson_ls7a_fan" binds the four channels in its
place and presents them as one hwmon device named "ls7a_fan":

- **fanN_input:** The fan's speed in RPM, from the measured tachometer period.
- **fanN_pulses:** Tachometer pulses per revolution (1 to 4) used for
  "fanN_input". The "pulses" module parameter sets the initial value for both
  fans.
- **pwmN:** The fan's duty cycle from 0 to 255, while "pwmN_enable" is 1.
- **pwmN_enable:** 0 while firmware drives the fan, which is how the driver
  comes up, and 1 while the driver does. Writing 1 moves the channel's pad to
  its GPIO line and runs the fan from a timer there. Writing 0 stops the timer,
  puts the pad back on the PWM unit and refuses stores to "pwmN". Giving the
  channel back reads the multiplexer register instead of the driver's own
  record, so a channel left switched over by an earlier instance is recovered.
  Writing 2, the hardware monitoring interface's automatic mode, is refused
  with EOPNOTSUPP because nothing here closes a loop.

The channel registers hold the time the output is off, so the driver converts
between that and the duty cycle. Loading or unloading the driver doesn't change
a fan's duty cycle. Fan 1 uses channel 0 to drive and channel 1 to measure, and
fan 2 uses channels 3 and 2. Loongson's board conventions (the unified system
architecture specification, section 6) assign channel 0 to the CPU fan and
channel 1 to its speed. The "pwm_channel" and "tach_channel" module parameters
change the channels (`pwm_channel=0,3 tach_channel=1,2` is the default).

These are the speeds a 3A6000 CPU cooler on the first header ran at, with 2
pulses per revolution, which a tachometer confirmed:

    Duty cycle   100%   90%    70%    50%    30%    20%    0%
    ----------   ----   ----   ----   ----   ----   ----   ----
    RPM          4781   4539   3740   2524   1240   1134   1103

The fan never stops. Below about 20%, it stays at its minimum speed. The
firmware's setting, 36%, ran it at about 1,600 RPM. A second fan on the other
header confirmed the pairing of channel 3 with the drive pin and channel 2 with
the tachometer. Duty 0, 128 and 255 gave 555, 3,881 and 6,511 RPM, and its
speed was read while the duty was held. What the measured period reads after a
fan stops has not been verified.

**Firmware shares the control register.** Above roughly 40 °C something walks
both channels' duty by about 5 counts for every degree of the CPU's temperature
— up while the CPU warms and down while it cools — and stops once the reading
settles. The number is the same on both headers. Through a ramp from 34 to 48
°C sampled every two seconds, "pwm1" and "pwm2" were equal in all 120 samples,
stepping 51, 61, 77, 82, 87, 102, 107, 112, 117, 122 and 128 together and
unwinding the same way, so a chassis fan follows the CPU's temperature rather
than anything in the case. It is not Linux. Nothing shows up in "ps" or
"/proc/kallsyms" while the duty moves, the DSDT has no thermal or fan method,
and with all four channels unbound from "loongson_ls7a_fan" the registers are
still rewritten through a load run, with only a reader mapped. It acts in well
under half a second, and while working it re-initializes the bridge's own
temperature sensor. A single write to that sensor's config register at 0x400
was back to its old value within 500 ms. Neither the 3A6000 nor the LS7A2000
manual describes a bridge feature that would do this, the firmware's setup
variables contain no fan option, and 461 MiB of reserved memory holds no duty
table and no fan or thermal string, so this is undocumented firmware working
behind the driver.

Its temperature does not come from the bridge's sensor block. Holding that
block in voltage mode (config bits 3:2 to 10, which sets the mode flag at
status bit 48 and puts 1.233 V where the temperature field was) for 150 seconds
left the staircase running step for step. The duty went 0, 117, 128, 133, 138,
143, 148 as the CPU crossed 47 to 52 °C. The block's powerdown bit is not a
switch either. It is set in the normal working state, and that block's
interrupt outputs are disabled with only a 63 °C threshold left in the control
register.

**Turning it off means taking the pin away.** The pad multiplexer is the
chip-config register at 0x10010440 (Linux's own LS7A map puts that block at
"LS7A_PCH_REG_BASE + 0x10000"), and its bit 0 "pwm0_sel" chooses the CPU
fan's control pin: 1 for the PWM unit, 0 for GPIO04, matching the datasheet's
pin table that pairs PWM0 with GPIO04 and says each pin is switched on its
own. It read 0xffffefff, bits 0 to 3 set, all four PWM pins on the PWM unit,
and the GPIO block at 0x100e0000 had output-enable bits 4 to 7 set, which is
how pins that are not acting as GPIO look. Clearing bit 0 moves the pin, and
firmware's writes then miss it:

    GPIO04 driven   fan1_input
    -------------   ----------
    high            4,730 RPM, with "pwm1" still 143 and still being written
    low             1,109 RPM, the fan's minimum
    mux restored    1,108 RPM at duty 0, 4,853 RPM at 255, as before

Drive the pin before switching the multiplexer so it never floats, and put bit
0 back to hand the channel over. This is the only way found that stops the
firmware's control without racing it. It went on writing the duty register and
the sensor config through the whole test and never touched the multiplexer.
"/dev/mem" does not reach the chip-config block, where reads return no data, so
this needs a kernel component.

Speed control survives the handoff, because the pin can be pulsed. An hrtimer
toggling bit 4 asked for 15, 30 and 75 % of the period at 5 kHz and delivered
15.1, 30.1 and 75.2 %, measured from the edges themselves. The carrier hardly
matters, since the fan's own driver integrates the current. Duties of 45, 60
and 75 % gave 2,248, 3,207 and 3,987 RPM at 5 kHz and 2,210, 3,125 and 3,990
RPM at 200 Hz, against the PWM unit's 1,891 RPM at 40 %, 3,129 at 60 % and
4,068 at 80 %. The limit is the bridge, not the fan. Writing that GPIO costs
microseconds, so a phase shorter than about 14 µs stretches and the duty that
arrives is not the one asked for. At the unit's 25 kHz a requested 15 % came
out as 35 % and 75 % as 65 %, while at 10 kHz and below the error stays under a
tenth of a point, so a software PWM worth using sits near 5 kHz rather than 25
kHz. Two timer callbacks per period costs nothing measurable, and the
tachometer is a separate channel in the PWM block, so "fan1_input" keeps
reporting throughout. Below roughly 35 % duty the fan sits at its minimum
whatever drives it.

**Manual control runs the pin from GPIO, not from the PWM unit**, because
firmware writes the unit's registers too and would take the fan back. Writing
1 to "pwmN_enable" switches that channel's pad over to its GPIO line (the
datasheet pairs PWM0 with GPIO04 through PWM3 with GPIO07) and pulses it from a
timer at "gpio_freq" hertz, 5000 by default and writable while loaded; the
lines are requested from "ls7a_gpio", so "/sys/kernel/debug/gpio" shows the
line held by the channel's device, its direction "out" while enabled and back
to "in" once handed back. "gpio_chip" and "gpio_line" select the line on boards
wired differently. Reading "pwmN" tells the two states apart. While enabled it
is the duty the driver holds, and while disabled it is what firmware has in the
channel, which is what moves by itself above about 40 °C.

Measured on the machine, one minute of load on all 8 CPUs with the duty held at
153. "pwm1" stayed 153 from 38 °C to 51 °C and the fan stayed between 3,132 and
3,225 RPM. With "pwm1_enable" written 0 the same load took "pwm1" from 107 to
143 as the temperature went from 39 to 51 °C and the fan with it, and cooling
left it at 97 and 1,772 RPM. The speeds are the ones the PWM unit gives. Duty
153 ran the fan at 3,225 RPM against the unit's 3,129 at the same duty, and 200
gave 4,137. Switching the pad happens with the line already driven low, so the
fan's control input never floats, and handing it back returns the line to
input, which is how firmware leaves it.

Who drives the pin is settled by the multiplexer register, so both ends of the
handoff act on that register rather than on a record of who holds the channel.
The difference shows up when the two disagree. A pin left on its GPIO line with
no timer behind it holds whatever level it last had, and nothing else can move
it. Cycling "pwm2_enable" produced that state once and left fan 2 at 6,568 RPM
while "pwm2_enable" read 0, with the fan at full speed as the CPU cooled and
through further writes of 0, until the machine was rebooted. How the register
and the record came apart was not reproduced. A write of 0 now restores the pad
from the register even when this instance never took the channel, and loading
the driver restores any pad it finds on its GPIO line, driving the line low
first so the fan is never floated on the way. A load that finds one says "pin
left under GPIO control, handing it back".

Holding a duty cycle in the register instead is a race, and a winnable one. A
kernel thread writing every 2 ms kept its own value in 144 of 147 samples, so a
timer that re-asserts "pwm1" wins most of the time. A userspace timer is far
slower than that. The controller only moves the register around the CPU's
whole-degree steps, though. At a steady 36 °C it left 0, 82 and 255 where they
were for minutes, so a written value survives while the CPU is cool.

**Files:**
- **loongson_ls7a_fan.c:** The driver.
- **Makefile, AKMBUILD:** Build file and akms recipe.
- **loongson-ls7a-fan.conf:** Blacklists "pwm_loongson" and sets the pulses per
  revolution when installed in "/etc/modprobe.d".

**Installation:**

    $ make install-fan
    ...
    $ sensors 'ls7a_fan-*'
    ls7a_fan-isa-0000
    Adapter: ISA adapter
    fan1:        1575 RPM
    fan2:           0 RPM

### Setting the Fan Speed ###

The files are in the "ls7a_fan" hwmon directory, whose number varies. This
takes the first fan away from firmware and sets it to 50%:

    $ cd "$(dirname "$(grep -l ls7a_fan /sys/class/hwmon/hwmon*/name)")"
    $ cat pwm1_enable pwm1 fan1_input
    0
    97
    1727
    $ echo 1 > pwm1_enable
    $ echo 128 > pwm1
    $ cat fan1_input
    2596

While "pwm1_enable" is 0, a store to "pwm1" is refused with EPERM, because
firmware owns the channel. The setting doesn't survive a reboot. The driver
comes up with control disabled and firmware sets its own duty cycle at boot.

PC Speaker (beeper/)
--------------------

Loongson's board conventions (the Loongson CPU unified system architecture
specification, section 6) reserve LS7A GPIO0 for the board's buzzer, active
low. Firmware describes no PC speaker device, and Linux's own PC speaker driver
doesn't support LoongArch. On the Loongson 3A6000 CoreBoard XC LS3A6M, the
buzzer is passive: it is silent at either steady level and sounds only while
the line toggles.

"loongson_ls7a_beeper" toggles the line from a high-resolution timer at the
requested pitch, from 20 Hz to 20 kHz, and leaves it low, where the firmware
leaves it, when silent. It registers as "pcspkr" with the PC speaker's bell and
tone input events, so the console bell, beep and other tools that open
"/dev/input/by-path/platform-pcspkr-event-spkr" work unchanged. The timer fires
twice per cycle of the tone while it sounds and not at all otherwise. On other
boards, the "gpio_chip" (default "ls7a_gpio") and "gpio_line" (default 0)
module parameters select the line.

Sampling the line on a 3A6000 showed it toggling at 440, 998 and 3000 Hz for
those tones and at 997 Hz for the bell, which plays 1000 Hz.

**Files:**
- **loongson_ls7a_beeper.c:** The driver.
- **Makefile, AKMBUILD:** Build file and akms recipe.
- **loongson-ls7a-beeper.conf:** Loads the module at boot when installed in
  "/etc/modules-load.d". The buzzer has no firmware description, so nothing
  loads the module on demand.

**Installation:**

The beep program is in Alpine's "beep" package.

    $ make install-beeper
    ...
    $ apk add beep
    ...
    $ beep -f 600 -l 150 -r 2

Bridge Temperature (thermal/)
-----------------------------

The LS7A2000 bridge has a temperature sensor of its own, separate from the
CPU's (chapter 6 of the LS7A2000 user manual). Its registers sit at offset
0x400 of the bridge's interrupt controller, whose base address the ACPI MADT
gives in its Bridge I/O PIC entries, but firmware describes no device for it,
so Linux doesn't read it. Like Intel's PCH sensor and Loongson's own SoC
sensors, it belongs in the thermal subsystem rather than hwmon:
"loongson_ls7a_thermal" registers one thermal zone of type "ls7a" per bridge
the MADT lists. With "CONFIG_THERMAL_HWMON", which Alpine's kernel sets, the
zone also appears in hwmon and in sensors as "ls7a-virtual-0".

The driver only reads the sensor; it uses the monitoring point and sampling
rate the firmware set. The status register holds the temperature in whole
degrees and a 14-bit raw sample, which the driver converts with:

    temperature (°C) = raw * 731 / 16384 - 273

The manual doesn't give the conversion; it was fitted on a 3A6000 board to the
register's own whole-degree field, which is that value rounded down. The
field changed from 47 to 48 °C between raw values 7194 and 7195 and from 48 to
49 °C between 7217 and 7218, where the formula crosses those degrees, and
rounding the formula down matched the field in all 39,461 samples taken from
47 to 50 °C. One raw step is about 0.045 °C. The bridge read 47 to 49 °C at
idle and barely moved under CPU or disk load, which heat it little.

**Files:**
- **loongson_ls7a_thermal.c:** The driver.
- **Makefile, AKMBUILD:** Build file and akms recipe.
- **loongson-ls7a-thermal.conf:** Loads the module at boot when installed in
  "/etc/modules-load.d". The sensor has no firmware description, so nothing
  loads the module on demand.

**Installation:**

    $ make install-thermal
    ...
    $ sensors 'ls7a-*'
    ls7a-virtual-0
    Adapter: Virtual device
    temp1:        +49.1°C
    $ grep . /sys/class/thermal/thermal_zone*/type
    /sys/class/thermal/thermal_zone0/type:ls7a
    $ cat /sys/class/thermal/thermal_zone0/temp
    49177

Board-Data Flash (flash/)
-------------------------

Loongson's board conventions (the Loongson CPU unified system architecture
specification, sections 5 and 6) put an SPI flash on chip select 0 of the LS7A
bridge's SPI controller to hold board data: the bridge GMAC's MAC addresses,
the integrated GPU's display parameters and the board serial number. Linux
drives the controller ("spi-loongson-pci"), but firmware describes no device on
it, so nothing reads the flash. "loongson_ls7a_flash" attaches a device to each
LS7A SPI controller's chip select 0, reads the chip with only the JEDEC ID
(0x9F) and READ (0x03) commands, and exposes all of it, unparsed, as a
read-only nvmem device: "/sys/bus/nvmem/devices/ls7a-flash0/nvmem". The layout
of the data differs between boards and firmware, so the driver leaves it to
the reader.

The chip's size comes from the third byte of its JEDEC ID, which most SPI NOR
vendors set to the base-2 logarithm of the capacity; for a chip that doesn't,
the "size" module parameter gives it in bytes. The file is readable only by
root unless the "world_readable" module parameter is set, and "max_speed_hz"
sets the SPI clock (default 10 MHz).

On a 3A6000 board, the flash was a 512 KiB Winbond W25X40 (JEDEC ID ef 30 13)
holding only the GMAC's MAC address in its first 6 bytes, and the file's
contents matched the chip as read through the controller's memory-mapped
window. Reading the whole chip took about 12 seconds at any clock from 10 to 50
MHz: the controller driver waits for each byte, so per-byte overhead, not the
SPI clock, sets the speed.

**Files:**
- **loongson_ls7a_flash.c:** The driver.
- **Makefile, AKMBUILD:** Build file and akms recipe.
- **loongson-ls7a-flash.conf:** Loads the module at boot when installed in
  "/etc/modules-load.d". Firmware doesn't describe the flash, so nothing loads
  the module on demand.

**Installation:**

    $ make install-flash
    ...
    $ ls -l /sys/bus/nvmem/devices/ls7a-flash0/nvmem
    -r-------- 1 root root 524288 Nov 30 19:30 /sys/bus/nvmem/devices/ls7a-flash0/nvmem
    $ head -c 16 /sys/bus/nvmem/devices/ls7a-flash0/nvmem | od -A x -t x1
    000000 bc fc e7 ca 00 c0 ff ff ff ff ff ff ff ff ff ff
    000010
