/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_SETUP_H
#define _ASM_EMEX64_SETUP_H

#include <uapi/asm-generic/setup.h>

#ifndef __ASSEMBLER__

struct emex64_board {
	unsigned long memory_size;
	unsigned long firmware_end;
	unsigned long fb_base;
	unsigned long fb_width;
	unsigned long fb_height;
	unsigned long gpu_regs;
	unsigned long cores;
	unsigned long efi_system_table;
	unsigned long efi_mmap;
	unsigned long efi_mmap_size;
	unsigned long efi_mmap_desc_size;
	const char *cmdline;
};

extern struct emex64_board emex64_board;

#ifdef CONFIG_RANDOMIZE_BASE
extern unsigned long emex64_kaslr_offset;

static inline unsigned long kaslr_offset(void)
{
	return emex64_kaslr_offset;
}

void relocate_kernel(const unsigned long *bi);
#else
static inline unsigned long kaslr_offset(void)
{
	return 0;
}
#endif /* CONFIG_RANDOMIZE_BASE */

void emex64_early_console(void);
extern bool emex64_boot_console_used;
extern bool emex64_display;
extern bool emex64_ktrr;

unsigned long emex64_pci_find(unsigned int vendor, unsigned int device, unsigned long *bar0, unsigned int *irq);
void emex64_pci_enable(unsigned long cfg, unsigned long control);
unsigned long emex64_pci_slot(unsigned int dev, unsigned int *vendor, unsigned int *device);
void emex64_pci_resources(unsigned long cfg, unsigned long *bar0, unsigned int *irq);
unsigned long emex64_pci_bar0(unsigned long cfg);
#define EMEX64_PCI_VENDOR	0xe640
#define EMEX64_PCI_MEM		(1 << 0)
#define EMEX64_PCI_MASTER	(1 << 1)
#define EMEX64_PCI_IRQ		(1 << 2)
#ifdef CONFIG_EMEX64_FB
void emex64_fb_setup(void);
#else
static inline void emex64_fb_setup(void) { }
#endif
#ifdef CONFIG_SMP
void smp_init_cpus(void);
#else
static inline void smp_init_cpus(void) { }
#endif
#endif

#endif /* _ASM_EMEX64_SETUP_H */
