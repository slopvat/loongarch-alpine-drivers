# AI Disclosure: AI-generated (claude-opus-5-5); out-of-tree build of
# loongson_ls7a_thermal.c. See ../README.md.
obj-m := loongson_ls7a_thermal.o

KERNEL_DIR ?= /lib/modules/$(shell uname -r)/build

all:
	$(MAKE) -C $(KERNEL_DIR) M=$(CURDIR) modules

clean:
	$(MAKE) -C $(KERNEL_DIR) M=$(CURDIR) clean
