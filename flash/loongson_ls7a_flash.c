// SPDX-License-Identifier: GPL-2.0
/*
 * Read-only access to the SPI flash that Loongson's board conventions put
 * on chip select 0 of the LS7A bridge's SPI controller. The flash holds
 * board data (the bridge GMAC's MAC addresses, the integrated GPU's display
 * parameters, the board serial number), but firmware describes no device
 * for it. This module attaches one to the controller that spi-loongson-pci
 * already drives, reads the chip with JEDEC ID (0x9F) and READ (0x03)
 * commands only, and exposes the whole chip as a read-only nvmem device,
 * /sys/bus/nvmem/devices/ls7a-flash0/nvmem.
 *
 * AI Disclosure:
 * - Authorship: AI-generated
 * - Models: claude-opus-5-5 (Anthropic)
 * - Scope: Written from the SPI conventions in Loongson's unified system
 *   architecture specification and tested on a Loongson 3A6000 board
 *   (XC-LS3A6M, firmware 1203) with a 512 KiB flash.
 * - References: Loongson CPU unified system architecture specification
 *   V4.3, sections 5 and 6; drivers/spi/spi-loongson-*.c in Linux.
 */

#include <linux/module.h>
#include <linux/nvmem-provider.h>
#include <linux/pci.h>
#include <linux/sizes.h>
#include <linux/spi/spi.h>

#define DRV_NAME "ls7a-flash"
#define MAX_BRIDGES 4

#define CMD_READ 0x03
#define CMD_RDID 0x9f
#define READ_CHUNK SZ_4K

static unsigned int max_speed_hz = 10000000;
module_param(max_speed_hz, uint, 0444);
MODULE_PARM_DESC(max_speed_hz, "SPI clock for reading the flash (10 MHz)");

static unsigned int size;
module_param(size, uint, 0444);
MODULE_PARM_DESC(size,
		 "Flash size in bytes if its JEDEC ID doesn't give one (0)");

static bool world_readable;
module_param(world_readable, bool, 0444);
MODULE_PARM_DESC(world_readable,
		 "Let every user read the nvmem file, not only root (N)");

static const struct pci_device_id ls7a_spi_ids[] = {
	{ PCI_DEVICE(PCI_VENDOR_ID_LOONGSON, 0x7a0b) },	/* LS7A1000 */
	{ PCI_DEVICE(PCI_VENDOR_ID_LOONGSON, 0x7a1b) },	/* LS7A2000 */
	{ }
};

static int ls7a_flash_read(void *priv, unsigned int offset, void *val,
			   size_t bytes)
{
	struct spi_device *spi = priv;
	u8 cmd[4];
	int ret;

	while (bytes) {
		size_t len = min_t(size_t, bytes, READ_CHUNK);
		struct spi_transfer xfers[2] = {
			{ .tx_buf = cmd, .len = sizeof(cmd) },
			{ .rx_buf = val, .len = len },
		};

		cmd[0] = CMD_READ;
		cmd[1] = offset >> 16;
		cmd[2] = offset >> 8;
		cmd[3] = offset;
		ret = spi_sync_transfer(spi, xfers, ARRAY_SIZE(xfers));
		if (ret)
			return ret;
		offset += len;
		val += len;
		bytes -= len;
	}
	return 0;
}

/*
 * The third JEDEC ID byte is log2 of the capacity for most SPI NOR
 * vendors. A chip that answers all zeros or all ones is absent.
 */
static int ls7a_flash_size(struct spi_device *spi, u32 *bytes)
{
	u8 cmd = CMD_RDID, id[3];
	int ret;

	ret = spi_write_then_read(spi, &cmd, 1, id, sizeof(id));
	if (ret)
		return ret;
	if ((!id[0] && !id[1] && !id[2]) ||
	    (id[0] == 0xff && id[1] == 0xff && id[2] == 0xff))
		return -ENODEV;

	dev_info(&spi->dev, "JEDEC ID %02x %02x %02x\n", id[0], id[1], id[2]);
	if (size)
		*bytes = size;
	else if (id[2] >= 0x0f && id[2] <= 0x18)	/* 32 KiB to 16 MiB */
		*bytes = 1U << id[2];
	else
		return dev_err_probe(&spi->dev, -EINVAL,
				     "unknown capacity; set the size parameter\n");
	return 0;
}

static int ls7a_flash_probe(struct spi_device *spi)
{
	struct nvmem_config config = {
		.name = "ls7a-flash",
		.id = NVMEM_DEVID_AUTO,
		.owner = THIS_MODULE,
		.dev = &spi->dev,
		.read_only = true,
		.root_only = !world_readable,
		.word_size = 1,
		.stride = 1,
		.reg_read = ls7a_flash_read,
		.priv = spi,
	};
	u32 bytes;
	int ret;

	ret = ls7a_flash_size(spi, &bytes);
	if (ret)
		return ret;
	config.size = bytes;
	return PTR_ERR_OR_ZERO(devm_nvmem_register(&spi->dev, &config));
}

static const struct spi_device_id ls7a_flash_ids[] = {
	{ DRV_NAME },
	{ }
};

static struct spi_driver ls7a_flash_driver = {
	.driver = {
		.name = DRV_NAME,
	},
	.id_table = ls7a_flash_ids,
	.probe = ls7a_flash_probe,
};

static struct spi_device *flash_devices[MAX_BRIDGES];
static int nr_flash_devices;

static int match_spi_controller(struct device *dev, const void *data)
{
	return dev->class && !strcmp(dev->class->name, "spi_master");
}

/*
 * Each LS7A SPI controller is a PCI function bound to spi-loongson-pci;
 * its spi_controller is the child device in the "spi_master" class.
 */
static void add_flash_devices(void)
{
	const struct pci_device_id *id;
	struct pci_dev *pdev;
	struct device *child;
	struct spi_board_info info = {
		.modalias = DRV_NAME,
		.chip_select = 0,
		.mode = SPI_MODE_0,
	};

	info.max_speed_hz = max_speed_hz;
	for (id = ls7a_spi_ids; id->vendor; id++) {
		pdev = NULL;
		while ((pdev = pci_get_device(id->vendor, id->device, pdev))) {
			struct spi_device *spi;

			if (nr_flash_devices == MAX_BRIDGES)
				break;
			child = device_find_child(&pdev->dev, NULL,
						  match_spi_controller);
			if (!child) {
				dev_warn(&pdev->dev,
					 "no SPI controller; is spi-loongson-pci loaded?\n");
				continue;
			}
			spi = spi_new_device(container_of(child,
							  struct spi_controller,
							  dev), &info);
			put_device(child);
			if (spi)
				flash_devices[nr_flash_devices++] = spi;
		}
		pci_dev_put(pdev);
	}
}

static int __init ls7a_flash_init(void)
{
	int ret;

	ret = spi_register_driver(&ls7a_flash_driver);
	if (ret)
		return ret;
	add_flash_devices();
	if (!nr_flash_devices) {
		spi_unregister_driver(&ls7a_flash_driver);
		return -ENODEV;
	}
	return 0;
}

static void __exit ls7a_flash_exit(void)
{
	while (nr_flash_devices--)
		spi_unregister_device(flash_devices[nr_flash_devices]);
	spi_unregister_driver(&ls7a_flash_driver);
}

module_init(ls7a_flash_init);
module_exit(ls7a_flash_exit);

MODULE_DESCRIPTION("Read-only access to the Loongson LS7A board-data flash");
MODULE_LICENSE("GPL");
MODULE_SOFTDEP("pre: spi-loongson-pci");
