# loongson-cpu-hwmon

An out-of-tree Linux kernel module that exposes the CPU temperature sensor
of Loongson-3 LoongArch processors (3A5000, 3A6000 and relatives) as a hwmon
device, so that "/sys/class/hwmon" and `sensors` work on boards whose
firmware provides no ACPI thermal zone.

The driver reads `LOONGARCH_IOCSR_CPUTEMP` (IOCSR offset 0x428) on a CPU of
each package, takes the low 8 bits as a signed byte of degrees Celsius and
reports it as `tempN_input` with a `Package N` label. The hwmon device is
named `cpu_hwmon`, the name used by the unmerged upstream patch it is based
on ("LoongArch: Add CPU HWMon platform driver", Huacai Chen, 2022, later
carried in openEuler's OLK-6.6 kernel). Unlike that patch, it never powers
the machine off: it only reports.

Mainline Linux has no driver for this sensor. The upstream patch was turned
down because the ACPI thermal zone was meant to cover it, but some boards
(e.g. the Loongson 3A6000 CoreBoard XC LS3A6M) ship firmware without one.

**AI Disclosure:**
- **Authorship:** AI-generated
- **Models:** claude-opus-5-5 (Anthropic)
- **Scope:** AI wrote the driver, build files and this README from
  investigation notes the user supplied, and built and tested the module on
  a 3A6000 machine.
- **References:**
  - "LoongArch: Add CPU HWMon platform driver" v2:
    <https://lwn.net/Articles/905092/>
  - openEuler OLK-6.6 version of the patch:
    <https://mailweb.openeuler.org/archives/list/kernel@openeuler.org/thread/5OIIPSMNJ7RAGTSEEW7EO4H4XPSFCC3F/>
  - akms: <https://github.com/jirutka/akms>

## Files

- loongson_cpu_hwmon.c: the driver.
- Makefile: kbuild glue for building against installed kernel headers.
- AKMBUILD: recipe for [akms][akms] (Alpine Kernel Module Support), which
  rebuilds the module whenever a new kernel is installed.
- loongson-cpu-hwmon.conf: loads the module at boot. Nothing references the
  device the module creates, so it is never loaded on demand.

## Installing on Alpine Linux

Install the kernel headers and akms (`linux-lts-dev` for the `lts` kernel),
copy the sources into "/usr/src" and let akms build and install them:

```sh
apk add akms linux-lts-dev
install -d /usr/src/loongson-cpu-hwmon-0.1
install -m 644 loongson_cpu_hwmon.c Makefile AKMBUILD \
    /usr/src/loongson-cpu-hwmon-0.1/
akms install loongson-cpu-hwmon-0.1
install -m 644 loongson-cpu-hwmon.conf /etc/modules-load.d/
modprobe loongson_cpu_hwmon
```

The module is unsigned, so loading it taints the kernel ("module
verification failed"); Alpine kernels don't enforce signatures.

## Building by hand

On other distributions, build against the running kernel's headers and load
the result:

```sh
make
insmod loongson_cpu_hwmon.ko
```

Set `KERNEL_DIR` to build against another kernel tree.

## Checking it

```sh
sensors
```

```
cpu_hwmon-isa-0000
Adapter: ISA adapter
Package 0:    +37.0°C
```

On a 3A6000 (one package) under Alpine's 6.18 kernel it read 36 to 39 °C at
idle and rose to 54 °C after 40 seconds of load on all 8 CPUs, falling back
once the load stopped. The decoding has not been compared against a
temperature shown by the firmware setup screen.

[akms]: https://github.com/jirutka/akms
