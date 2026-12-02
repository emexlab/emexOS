# SPDX-License-Identifier: GPL-2.0

include $(srctree)/lib/vdso/Makefile.include

vdso-syms := clock_gettime gettimeofday clock_getres time
obj-vdso := vgettimeofday.o note.o

ccflags-y := -fno-stack-protector -DDISABLE_BRANCH_PROFILING -fno-builtin
CFLAGS_vgettimeofday.o += -fPIC -include $(c-gettimeofday-y)
CFLAGS_REMOVE_vgettimeofday.o = $(CC_FLAGS_FTRACE) $(CC_FLAGS_LTO)

targets := $(obj-vdso) vdso.so vdso.so.dbg vdso.lds
obj-vdso := $(addprefix $(obj)/, $(obj-vdso))

obj-y += vdso.o
CPPFLAGS_vdso.lds += -P -C -U$(ARCH)

$(obj)/vdso.o: $(obj)/vdso.so

$(obj)/vdso.so.dbg: $(obj)/vdso.lds $(obj-vdso) FORCE
	$(call if_changed,vdsold_and_check)
LDFLAGS_vdso.so.dbg = -shared -soname=linux-vdso.so.1 --hash-style=both \
	--build-id=sha1 --eh-frame-hdr

$(obj)/%.so: OBJCOPYFLAGS := -S
$(obj)/%.so: $(obj)/%.so.dbg FORCE
	$(call if_changed,objcopy)

quiet_cmd_vdsold_and_check = VDSOLD  $@
      cmd_vdsold_and_check = $(LD) $(ld_flags) -T $(filter-out FORCE,$^) -o $@.tmp && \
                   $(OBJCOPY) $(patsubst %, -G __vdso_%, $(vdso-syms)) $@.tmp $@ && \
                   rm $@.tmp && \
                   $(cmd_vdso_check)
