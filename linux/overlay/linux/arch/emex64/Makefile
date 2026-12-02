# SPDX-License-Identifier: GPL-2.0

KBUILD_DEFCONFIG := emex64_defconfig

KBUILD_CFLAGS += -msoft-float -fno-omit-frame-pointer

KBUILD_CFLAGS += -march=la64e-v23
ifdef CONFIG_EMEX64_PAC_KERNEL
KBUILD_CFLAGS += -mbranch-protection=pac-ret
endif
KBUILD_AFLAGS += -msoft-float
KBUILD_LDFLAGS += -m elf64emex64

ifdef CONFIG_RELOCATABLE
LDFLAGS_vmlinux += -static -pie --no-dynamic-linker -z notext --apply-dynamic-relocs $(call ld-option, --pack-dyn-relocs=relr)
endif

CHECKFLAGS += -D__emex64__ -m64

head-y :=

libs-y += arch/emex64/lib/

boot := arch/emex64/boot
KBUILD_IMAGE := $(boot)/Image

all: Image

Image: vmlinux
	$(Q)$(MAKE) $(build)=$(boot) $(boot)/$@

archclean:
	$(Q)$(MAKE) $(clean)=$(boot)

define archhelp
  echo  '* Image         - the kernel, a UEFI application (arch/$(SRCARCH)/boot/Image)'
endef
