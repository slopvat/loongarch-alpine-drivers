# Builds and installs the LoongArch drivers, one module per folder. The
# install targets are for Alpine Linux: they copy each module's sources into
# SRC_DIR, build and install them with akms, install the configuration files
# and load the module in place of whatever version was loaded. See README.md.
#
# AI Disclosure:
# - Authorship: AI-generated
# - Models: claude-opus-5-5 (Anthropic)
# - Scope: Wraps the build and install commands of README.md.
.POSIX:

SRC_DIR = /usr/src
MODULES_LOAD_DIR = /etc/modules-load.d
MODPROBE_DIR = /etc/modprobe.d
LOCAL_DIR = /etc/local.d

all: hwmon cpufreq fan beeper thermal flash

.FORCE:

hwmon cpufreq fan beeper thermal flash: .FORCE
	cd $@ && $(MAKE)

clean:
	cd hwmon && $(MAKE) clean
	cd cpufreq && $(MAKE) clean
	cd fan && $(MAKE) clean
	cd beeper && $(MAKE) clean
	cd thermal && $(MAKE) clean
	cd flash && $(MAKE) clean

install: install-hwmon install-cpufreq install-fan install-beeper \
	install-thermal install-flash

# The sources go into a directory named after the AKMBUILD's module name and
# version, which is what akms looks for. "-r" rebuilds a version that is
# already installed so that edited sources take effect.
install-hwmon:
	cd hwmon && . ./AKMBUILD && \
	install -d "$(SRC_DIR)/$$modname-$$modver" && \
	install -m 644 loongson_cpu_hwmon.c Makefile AKMBUILD \
		"$(SRC_DIR)/$$modname-$$modver/" && \
	akms install -r "$(SRC_DIR)/$$modname-$$modver"
	install -d $(MODULES_LOAD_DIR)
	install -m 644 hwmon/loongson-cpu-hwmon.conf $(MODULES_LOAD_DIR)/
	if [ -d /sys/module/loongson_cpu_hwmon ]; then \
		rmmod loongson_cpu_hwmon; \
	fi
	modprobe loongson_cpu_hwmon

# The stock loongson3_cpufreq stays loaded after its probe fails; it is
# unloaded along with any older loongson3_cpufreq_smc0.
install-cpufreq:
	cd cpufreq && . ./AKMBUILD && \
	install -d "$(SRC_DIR)/$$modname-$$modver" && \
	install -m 644 loongson3_cpufreq_smc0.c Makefile AKMBUILD \
		"$(SRC_DIR)/$$modname-$$modver/" && \
	akms install -r "$(SRC_DIR)/$$modname-$$modver"
	install -d $(MODPROBE_DIR) $(LOCAL_DIR)
	install -m 644 cpufreq/loongson3-cpufreq-smc0.conf $(MODPROBE_DIR)/
	install -m 755 cpufreq/cpufreq-governor.start $(LOCAL_DIR)/
	rc-update add local default
	for module in loongson3_cpufreq loongson3_cpufreq_smc0; do \
		if [ -d "/sys/module/$$module" ]; then \
			rmmod "$$module" || exit; \
		fi; \
	done
	modprobe loongson3_cpufreq_smc0
	$(LOCAL_DIR)/cpufreq-governor.start

# pwm-loongson holds the PWM channels until it is unloaded; neither driver
# changes the fans' duty cycle when it is loaded or unloaded.
install-fan:
	cd fan && . ./AKMBUILD && \
	install -d "$(SRC_DIR)/$$modname-$$modver" && \
	install -m 644 loongson_ls7a_fan.c Makefile AKMBUILD \
		"$(SRC_DIR)/$$modname-$$modver/" && \
	akms install -r "$(SRC_DIR)/$$modname-$$modver"
	install -d $(MODPROBE_DIR)
	install -m 644 fan/loongson-ls7a-fan.conf $(MODPROBE_DIR)/
	for module in pwm_loongson loongson_ls7a_fan; do \
		if [ -d "/sys/module/$$module" ]; then \
			rmmod "$$module" || exit; \
		fi; \
	done
	modprobe loongson_ls7a_fan

install-beeper:
	cd beeper && . ./AKMBUILD && \
	install -d "$(SRC_DIR)/$$modname-$$modver" && \
	install -m 644 loongson_ls7a_beeper.c Makefile AKMBUILD \
		"$(SRC_DIR)/$$modname-$$modver/" && \
	akms install -r "$(SRC_DIR)/$$modname-$$modver"
	install -d $(MODULES_LOAD_DIR)
	install -m 644 beeper/loongson-ls7a-beeper.conf $(MODULES_LOAD_DIR)/
	if [ -d /sys/module/loongson_ls7a_beeper ]; then \
		rmmod loongson_ls7a_beeper; \
	fi
	modprobe loongson_ls7a_beeper

install-thermal:
	cd thermal && . ./AKMBUILD && \
	install -d "$(SRC_DIR)/$$modname-$$modver" && \
	install -m 644 loongson_ls7a_thermal.c Makefile AKMBUILD \
		"$(SRC_DIR)/$$modname-$$modver/" && \
	akms install -r "$(SRC_DIR)/$$modname-$$modver"
	install -d $(MODULES_LOAD_DIR)
	install -m 644 thermal/loongson-ls7a-thermal.conf $(MODULES_LOAD_DIR)/
	if [ -d /sys/module/loongson_ls7a_thermal ]; then \
		rmmod loongson_ls7a_thermal; \
	fi
	modprobe loongson_ls7a_thermal

install-flash:
	cd flash && . ./AKMBUILD && \
	install -d "$(SRC_DIR)/$$modname-$$modver" && \
	install -m 644 loongson_ls7a_flash.c Makefile AKMBUILD \
		"$(SRC_DIR)/$$modname-$$modver/" && \
	akms install -r "$(SRC_DIR)/$$modname-$$modver"
	install -d $(MODULES_LOAD_DIR)
	install -m 644 flash/loongson-ls7a-flash.conf $(MODULES_LOAD_DIR)/
	if [ -d /sys/module/loongson_ls7a_flash ]; then \
		rmmod loongson_ls7a_flash; \
	fi
	modprobe loongson_ls7a_flash

uninstall: uninstall-hwmon uninstall-cpufreq uninstall-fan uninstall-beeper \
	uninstall-thermal uninstall-flash

uninstall-hwmon:
	if [ -d /sys/module/loongson_cpu_hwmon ]; then \
		rmmod loongson_cpu_hwmon; \
	fi
	cd hwmon && . ./AKMBUILD && \
	akms uninstall "$$modname" && \
	rm -rf "$(SRC_DIR)/$$modname-$$modver"
	rm -f $(MODULES_LOAD_DIR)/loongson-cpu-hwmon.conf

# Leaves the OpenRC "local" service in the default runlevel, since other
# scripts in LOCAL_DIR may rely on it, and loads the stock driver back.
uninstall-cpufreq:
	if [ -d /sys/module/loongson3_cpufreq_smc0 ]; then \
		rmmod loongson3_cpufreq_smc0; \
	fi
	cd cpufreq && . ./AKMBUILD && \
	akms uninstall "$$modname" && \
	rm -rf "$(SRC_DIR)/$$modname-$$modver"
	rm -f $(MODPROBE_DIR)/loongson3-cpufreq-smc0.conf
	rm -f $(LOCAL_DIR)/cpufreq-governor.start
	modprobe loongson3_cpufreq

uninstall-fan:
	if [ -d /sys/module/loongson_ls7a_fan ]; then \
		rmmod loongson_ls7a_fan; \
	fi
	cd fan && . ./AKMBUILD && \
	akms uninstall "$$modname" && \
	rm -rf "$(SRC_DIR)/$$modname-$$modver"
	rm -f $(MODPROBE_DIR)/loongson-ls7a-fan.conf
	modprobe pwm_loongson

uninstall-beeper:
	if [ -d /sys/module/loongson_ls7a_beeper ]; then \
		rmmod loongson_ls7a_beeper; \
	fi
	cd beeper && . ./AKMBUILD && \
	akms uninstall "$$modname" && \
	rm -rf "$(SRC_DIR)/$$modname-$$modver"
	rm -f $(MODULES_LOAD_DIR)/loongson-ls7a-beeper.conf

uninstall-thermal:
	if [ -d /sys/module/loongson_ls7a_thermal ]; then \
		rmmod loongson_ls7a_thermal; \
	fi
	cd thermal && . ./AKMBUILD && \
	akms uninstall "$$modname" && \
	rm -rf "$(SRC_DIR)/$$modname-$$modver"
	rm -f $(MODULES_LOAD_DIR)/loongson-ls7a-thermal.conf

uninstall-flash:
	if [ -d /sys/module/loongson_ls7a_flash ]; then \
		rmmod loongson_ls7a_flash; \
	fi
	cd flash && . ./AKMBUILD && \
	akms uninstall "$$modname" && \
	rm -rf "$(SRC_DIR)/$$modname-$$modver"
	rm -f $(MODULES_LOAD_DIR)/loongson-ls7a-flash.conf
