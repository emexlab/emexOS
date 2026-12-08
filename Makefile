# emexOS Makefile lol
PROJECT_ROOT := $(CURDIR)

EMEXTOOLCHAIN := EmexToolchain
EMEXTOOLCHAIN_BUILD := $(EMEXTOOLCHAIN)/build
EMEX64_LLVM := $(PROJECT_ROOT)/$(EMEXTOOLCHAIN)/llvm/install/bin
EMEX64VM := $(EMEXTOOLCHAIN_BUILD)/bin/emex64vm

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

EDEVICERESTORE_TOOL := Build/edevicerestore
EDEVICERESTORE_SRC := tools/edevicerestore/*.c
EDEVICERESTORE_CFLAGS := $(shell pkg-config --cflags libzip libplist-2.0 libcrypto libusb-1.0 libcurl json-c)
EDEVICERESTORE_LIBS := $(shell pkg-config --libs libzip libplist-2.0 libcrypto libusb-1.0 libcurl json-c)

IRECOVERY := $(PROJECT_ROOT)/Build/irecovery
IRECOVERY_CFLAGS := -I$(IRECOVERY)/include
IRECOVERY_LDFLAGS := -L$(IRECOVERY)/lib -Wl,-rpath,$(IRECOVERY)/lib -lusb_udc -lirecovery-1.0

ifeq ($(shell uname -s),Linux)
IRECOVERY_LDFLAGS := -L$(IRECOVERY)/lib \
    -Wl,-rpath,$(IRECOVERY)/lib \
    -Wl,--no-as-needed -lusb_udc -Wl,--as-needed \
    -lirecovery-1.0
endif

KERNEL_CFLAGS := --target=emex64-unknown-elf -ffreestanding -fno-builtin -fno-stack-protector -O2 -Wall -fno-jump-tables -Isnu -I$(EBOOT)/include -I$(EBOOT_BUILD)/include -I$(EMEXTOOLCHAIN)/EmexToolchain/include/public -fPIC -fvisibility=hidden
KERNEL_LDFLAGS := -shared -Bsymbolic -z max-page-size=0x1000 -e _start -T snu/kernelcache.lds

KERNELCACHE_SOURCES := snu/main.c snu/icm.c snu/exception.c snu/arch/emex64/mm/pmm.c snu/arch/emex64/mm/pmap.c snu/arch/emex64/mm/kmalloc.c snu/arch/emex64/time.c
KERNELCACHE_OBJECTS := $(patsubst snu/%.c,Build/snu/%.o,$(KERNELCACHE_SOURCES))
KERNELCACHE_IM4P := Build/kernelcache.im4p
KERNELCACHE := Build/kernelcache.img4

BUILD_STYLE ?= DEVELOPMENT

.PHONY: all eboot eboot-tools verbose quiet run run-verbose clean clean-all

all: $(EMEX64VM) eboot

Build:
	mkdir -p $@

eboot-tools:
	CLICOLOR_FORCE=1 cmake -S $(EBOOT) -B $(EBOOT_BUILD) -G Ninja \
		-DCMAKE_COLOR_DIAGNOSTICS=ON \
		-DBUILD_STYLE="$(BUILD_STYLE)" \
		-DIMG4_KEYS="$(abspath $(IMG4_KEYS))"
	cmake --build $(EBOOT_BUILD) --target host_tools ecid

Build/snu/%.o: snu/%.c | $(EMEX64_LLVM)/clang
	@mkdir -p $(dir $@)
	$(CC) $(KERNEL_CFLAGS) -c $< -o $@

Build/snu.elf: $(KERNELCACHE_OBJECTS) snu/kernelcache.lds
	$(LD) $(KERNEL_LDFLAGS) -o $@ $(KERNELCACHE_OBJECTS)

$(KERNELCACHE_IM4P): Build/snu.elf eboot-tools
	$(IMG4) --kbag prod:00112233445566778899aabbccddeeff:0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef pack krnl "SNU 1.0.0" $< $@

eboot: $(KERNELCACHE_IM4P)
	CLICOLOR_FORCE=1 cmake -S $(EBOOT) -B $(EBOOT_BUILD) -G Ninja \
		-DCMAKE_COLOR_DIAGNOSTICS=ON \
		-DBUILD_STYLE="$(BUILD_STYLE)" \
		-DIMG4_KEYS="$(abspath $(IMG4_KEYS))" \
		-DEXTRA_BOOT_IM4P="$(abspath $(KERNELCACHE_IM4P))" \
		-DEXTRA_DISK_FILES="$(abspath $(KERNELCACHE))"
	cmake --build $(EBOOT_BUILD)

$(NVRAM_TOOL): tools/nvram/main.c $(EBOOT)/src/nvram.c | Build
	cc -O2 -Wall -I$(EBOOT)/include -o $@ tools/nvram/main.c $(EBOOT)/src/nvram.c

$(EDEVICERESTORE_TOOL): tools/edevicerestore/*.c | Build Build/irecovery/bin/irecovery
	cc -O2 -Wall $(IRECOVERY_CFLAGS) -o $@ tools/edevicerestore/*.c $(IRECOVERY_LDFLAGS) $(EDEVICERESTORE_CFLAGS) $(EDEVICERESTORE_LIBS)

$(EMEX64_LLVM)/clang:
	$(EMEXTOOLCHAIN)/llvm/build.sh

$(EMEX64VM):
	CLICOLOR_FORCE=1 cmake -S $(EMEXTOOLCHAIN) -B $(EMEXTOOLCHAIN_BUILD) -G Ninja \
		-DCMAKE_COLOR_DIAGNOSTICS=ON
	cmake --build $(EMEXTOOLCHAIN_BUILD)

verbose: $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=-v

quiet: $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" -d boot-args

run: all $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=
	$(EMEX64VM) --bootrom $(FIRMWARE) --ecid $$(cat $(ECID)) --nvme $(DISK) --display on --display:resolution 800 600 -m:gb 2

run-verbose: all $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=-v
	$(EMEX64VM) --bootrom $(FIRMWARE) --ecid $$(cat $(ECID)) --nvme $(DISK) --display on --display:resolution 800 600 -m:gb 2

run-dfu: all $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=
	sh ./bootd.sh

run-dfu-verbose: all $(NVRAM_TOOL)
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=-v
	sh ./bootd.sh

Build/Shira_Linux_1.0.0_1A1_Restore.epsw:
	linux/build.sh

Build/irecovery/bin/irecovery:
	sh tools/irecovery/build.sh

# recovery

run-recovery-verbose: all $(NVRAM_TOOL) Build/irecovery/bin/irecovery
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=-v
	sh ./bootr.sh

run-recovery: all $(NVRAM_TOOL) Build/irecovery/bin/irecovery
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=
	sh ./bootr.sh

# linux

run-dfu-linux-verbose: all $(NVRAM_TOOL) $(EDEVICERESTORE_TOOL) Build/Shira_Linux_1.0.0_1A1_Restore.epsw
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=-v
	sh ./bootl.sh

run-dfu-linux: all $(NVRAM_TOOL) $(EDEVICERESTORE_TOOL) Build/Shira_Linux_1.0.0_1A1_Restore.epsw
	$(NVRAM_TOOL) -f "$(NVRAM)" boot-args=
	sh ./bootl.sh

clean:
	rm -rf $(EBOOT_BUILD)
	rm -rf $(EMEXTOOLCHAIN_BUILD)
	rm -rf Build

clean-all: clean
	rm -rf $(EMEXTOOLCHAIN)/llvm/build
	rm -rf $(EMEXTOOLCHAIN)/llvm/install
	rm -rf $(EMEXTOOLCHAIN)/llvm/llvm-project
	-hdiutil eject linux/build-gnu/glibc-volume
	rm -rf linux/Build linux/build-gnu linux/debs linux/src
