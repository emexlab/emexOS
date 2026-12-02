/* SPDX-License-Identifier: GPL-2.0 */

#include <asm/page.h>

#define PE_MACHINE_EMEX64				0x0E64
#define PE_MAGIC_PE32PLUS				0x020B
#define PE_SUBSYSTEM_EFI_APPLICATION	10
#define PE_CHARACTERISTICS				0x0206
#define PE_SECTION_TEXT					0x60000020
#define PE_SECTION_DATA					0xC0000040
#define PE_SECTION_ALIGNMENT			0x1000
#define PE_FILE_ALIGNMENT				0x200

	.macro	__EFI_PE_HEADER
efi_header:
	.ascii	"MZ"
	.fill	58, 1, 0
	.long	pe_header - efi_header

pe_header:
	.long	0x00004550								/* "PE", and two zeros */
	.short	PE_MACHINE_EMEX64						/* Machine */
	.short	pe_section_count						/* NumberOfSections */
	.long	0										/* TimeDateStamp */
	.long	0										/* PointerToSymbolTable */
	.long	0										/* NumberOfSymbols */
	.short	pe_section_table - pe_optional_header	/* SizeOfOptionalHeader */
	.short	PE_CHARACTERISTICS						/* Characteristics */

pe_optional_header:
	.short	PE_MAGIC_PE32PLUS						/* Magic */
	.byte	0x02									/* MajorLinkerVersion */
	.byte	0x14									/* MinorLinkerVersion */
	.long	__pecoff_text_size						/* SizeOfCode */
	.long	__pecoff_data_virt_size					/* SizeOfInitializedData */
	.long	0										/* SizeOfUninitializedData */
	.long	__pecoff_entry_rva						/* AddressOfEntryPoint */
	.long	EFI_HEADER_SIZE							/* BaseOfCode */

	.quad	0										/* ImageBase */
	.long	PE_SECTION_ALIGNMENT					/* SectionAlignment */
	.long	PE_FILE_ALIGNMENT						/* FileAlignment */
	.short	0										/* MajorOperatingSystemVersion */
	.short	0										/* MinorOperatingSystemVersion */
	.short	1										/* MajorImageVersion */
	.short	0										/* MinorImageVersion */
	.short	0										/* MajorSubsystemVersion */
	.short	0										/* MinorSubsystemVersion */
	.long	0										/* Win32VersionValue */
	.long	__pecoff_image_size						/* SizeOfImage */
	.long	EFI_HEADER_SIZE							/* SizeOfHeaders */
	.long	0										/* CheckSum */
	.short	PE_SUBSYSTEM_EFI_APPLICATION			/* Subsystem */
	.short	0										/* DllCharacteristics */
	.quad	0										/* SizeOfStackReserve */
	.quad	0										/* SizeOfStackCommit */
	.quad	0										/* SizeOfHeapReserve */
	.quad	0										/* SizeOfHeapCommit */
	.long	0										/* LoaderFlags */
	.long	(pe_section_table - .) / 8				/* NumberOfRvaAndSizes */

	.quad	0										/* ExportTable */
	.quad	0										/* ImportTable */
	.quad	0										/* ResourceTable */
	.quad	0										/* ExceptionTable */
	.quad	0										/* CertificationTable */
	.quad	0										/* BaseRelocationTable */

pe_section_table:
	.ascii	".text\0\0\0"
	.long	__pecoff_text_size						/* VirtualSize */
	.long	EFI_HEADER_SIZE							/* VirtualAddress */
	.long	__pecoff_text_size						/* SizeOfRawData */
	.long	EFI_HEADER_SIZE							/* PointerToRawData */
	.long	0										/* PointerToRelocations */
	.long	0										/* PointerToLinenumbers */
	.short	0										/* NumberOfRelocations */
	.short	0										/* NumberOfLinenumbers */
	.long	PE_SECTION_TEXT							/* Characteristics */

	.ascii	".data\0\0\0"
	.long	__pecoff_data_virt_size					/* VirtualSize */
	.long	__pecoff_data_rva						/* VirtualAddress */
	.long	__pecoff_data_raw_size					/* SizeOfRawData */
	.long	__pecoff_data_rva						/* PointerToRawData */
	.long	0										/* PointerToRelocations */
	.long	0										/* PointerToLinenumbers */
	.short	0										/* NumberOfRelocations */
	.short	0										/* NumberOfLinenumbers */
	.long	PE_SECTION_DATA							/* Characteristics */

	.set	pe_section_count, (. - pe_section_table) / 40

	.balign	EFI_HEADER_SIZE
	.endm
