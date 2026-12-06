# SPDX-License-Identifier: GPL-2.0

extra-y := vmlinux.lds
 
obj-y := head.o entry.o traps.o process.o signal.o ptrace.o setup.o irq.o time.o syscall_table.o stacktrace.o

quiet_cmd_stubcheck = STUBCHK $<
      cmd_stubcheck = $(OBJDUMP) -r $< | awk ' \
		/^RELOCATION RECORDS FOR/ { skip = ($$0 ~ /debug|eh_frame|BTF|note/) } \
		!skip && /R_EMEX64_(ABS64|GOT|GLOB_DAT|JUMP_SLOT|RELATIVE|PLT64|TPOFF|DTP|TLS)/ { print; bad = 1 } \
		END { exit bad }' >&2 || { echo "$<: an address in the EFI stub (above)" >&2; exit 1; }; \
		touch $@

obj-$(CONFIG_SMP) += smp.o
obj-$(CONFIG_EFI) += efi.o
obj-$(CONFIG_RELOCATABLE) += relocate.o
obj-$(CONFIG_MODULES) += module.o
obj-$(CONFIG_PERF_EVENTS) += perf_callchain.o
obj-$(CONFIG_GENERIC_GETTIMEOFDAY) += vdso.o vdso/
