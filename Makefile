# emexOS Makefile lol
PROJECT_ROOT := $(CURDIR)
EMEX64_LLVM  := $(PROJECT_ROOT)/EmexToolchain/llvm/install/bin
EMEX64VM     := EmexToolchain/build/bin/emex64vm

CC := $(EMEX64_LLVM)/clang
LD := $(EMEX64_LLVM)/ld.lld

IMG4_KEYS ?= $(HOME)/.emexlabs/img4

EBOOT := eBoot
EBOOT_BUILD := $(EBOOT)/Build
IMG4 := $(EBOOT_BUILD)/tools/img4
ECID := $(EBOOT_BUILD)/ecid
FIRMWARE := $(EBOOT_BUILD)/img4/securerom.img
DISK := $(EBOOT_BUILD)/disk.img
NVRAM := $(FIRMWARE).nvram
NVRAM_TOOL := Build/nvram

KERNEL_CFLAGS  := --target=emex64-unknown-elf -ffreestanding -fno-builtin -fno-stack-protector -O2 -Wall -fno-jump-tables -Ikernel -I$(EBOOT)/include -I$(EBOOT_BUILD)/include -IEmexToolchain/EmexToolchain/include/public -fPIC -fvisibility=hidden -fno-plt
KERNEL_LDFLAGS := -shared -Bsymbolic -z max-page-size=0x1000 -e _start -T kernel/kernelcache.lds

KERNELCACHE_SOURCES := kernel/main.c kernel/icm.c kernel/arch/emex64/mm/pmm.c kernel/arch/emex64/mm/pmap.c kernel/arch/emex64/mm/kmalloc.c kernel/arch/emex64/time.c
KERNELCACHE_OBJECTS := $(patsubst kernel/%.c,Build/kernelcache/%.o,$(KERNELCACHE_SOURCES))
KERNELCACHE := Build/kernelcache.img4

.PHONY: all eboot eboot-tools verbose quiet run run-verbose clean clean-all

all: $(EMEX64VM) eboot

Build:
	mkdir -p $@

eboot-tools: $(EMEX64_LLVM)/clang
	$(MAKE) -C $(EBOOT) Build/tools/img4 Build/ecid IMG4_KEYS="$(IMG4_KEYS)"
	$(MAKE) -C $(EBOOT) "$(IMG4_KEYS)/signing.key" IMG4_KEYS="$(IMG4_KEYS)"

Build/kernelcache/%.o: kernel/%.c | $(EMEX64_LLVM)/clang
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

Build/kernelcache.elf: $(KERNELCACHE_OBJECTS) kernel/kernelcache.lds
	$(LD) $(KERNEL_LDFLAGS) -o $@ $(KERNELCACHE_OBJECTS)

$(KERNELCACHE): Build/kernelcache.elf eboot-tools
	$(IMG4) --ecid $$(cat $(ECID)) --kbag prod:00112233445566778899aabbccddeeff:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef sign "$(IMG4_KEYS)" krnl "SNU 1.0.0" $< $@

eboot: $(KERNELCACHE)
	$(MAKE) -C $(EBOOT) IMG4_KEYS="$(IMG4_KEYS)" EXTRA_DISK_FILES="$(abspath $(KERNELCACHE))"

$(NVRAM_TOOL): tools/nvram/main.c $(EBOOT)/src/nvram.c | Build
	cc -O2 -Wall -I$(EBOOT)/include -o $@ tools/nvram/main.c $(EBOOT)/src/nvram.c

$(EMEX64_LLVM)/clang:
	EmexToolchain/llvm/build.sh

$(EMEX64VM):
	$(MAKE) -C EmexToolchain all

verbose: $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=-v

quiet: $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" -d boot-args

run: all $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=
	$(EMEX64VM) -f $(FIRMWARE) --ecid $$(cat $(ECID)) --sata $(DISK) --display on --display:resolution 800 600 -m:mb 124

run-verbose: all $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=-v
	$(EMEX64VM) -f $(FIRMWARE) --ecid $$(cat $(ECID)) --sata $(DISK) --display on --display:resolution 800 600 -m:mb 124

clean:
	$(MAKE) -C $(EBOOT) clean
	$(MAKE) -C EmexToolchain clean
	rm -rf Build

clean-all: clean
	rm -rf EmexToolchain/llvm/build
	rm -rf EmexToolchain/llvm/install
	rm -rf EmexToolchain/llvm/llvm-project
