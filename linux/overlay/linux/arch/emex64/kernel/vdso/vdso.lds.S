/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/page.h>
#include <asm/vdso.h>
#include <vdso/datapage.h>

OUTPUT_ARCH(emex64)

SECTIONS
{
	VDSO_VVAR_SYMS

	. = SIZEOF_HEADERS;

	.hash			: { *(.hash) }				:text
	.gnu.hash		: { *(.gnu.hash) }
	.dynsym			: { *(.dynsym) }
	.dynstr			: { *(.dynstr) }
	.gnu.version	: { *(.gnu.version) }
	.gnu.version_d	: { *(.gnu.version_d) }
	.gnu.version_r	: { *(.gnu.version_r) }

	.dynamic		: { *(.dynamic) }			:text	:dynamic

	.rodata			: {
		*(.rodata .rodata.* .gnu.linkonce.r.*)
		*(.got.plt) *(.got)
		*(.data .data.* .gnu.linkonce.d.*)
		*(.dynbss)
		*(.bss .bss.* .gnu.linkonce.b.*)
	}						:text

	.note			: { *(.note.*) }			:text	:note

	.eh_frame_hdr	: { *(.eh_frame_hdr) }		:text	:eh_frame_hdr
	.eh_frame		: { KEEP (*(.eh_frame)) }	:text

	. = ALIGN(16);
	.text			: { *(.text .text.*) }		:text

	/DISCARD/		: { *(.comment) *(.note.GNU-stack) }
}

PHDRS
{
	text			PT_LOAD				FLAGS(5) FILEHDR PHDRS;
	dynamic			PT_DYNAMIC			FLAGS(4);
	note			PT_NOTE				FLAGS(4);
	eh_frame_hdr	PT_GNU_EH_FRAME;
}

VERSION
{
	LINUX_6.18 {
	global:
		__vdso_clock_gettime;
		__vdso_gettimeofday;
		__vdso_clock_getres;
		__vdso_time;
	local: *;
	};
}
