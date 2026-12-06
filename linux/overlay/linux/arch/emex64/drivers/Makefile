# SPDX-License-Identifier: GPL-2.0

obj-y += pci.o uart.o
obj-$(CONFIG_PCI) += pcibus.o
obj-$(CONFIG_EMEX64_SATA) += sata.o
obj-$(CONFIG_EMEX64_NVME) += nvme.o
CFLAGS_nvme.o := -I$(srctree)/drivers/nvme/host
obj-$(CONFIG_EMEX64_USB) += usb.o
obj-$(CONFIG_EMEX64_FB) += fb.o
obj-$(CONFIG_EMEX64_KBD) += kbd.o
obj-$(CONFIG_EMEX64_NET) += net.o
obj-$(CONFIG_EMEX64_SOUND) += snd.o
obj-$(CONFIG_EMEX64_VIRTIO) += virtio.o
obj-$(CONFIG_EMEX64_EFIVARS) += efivars.o
obj-$(CONFIG_EMEX64_UDC) += udc.o
obj-y += img4.o
