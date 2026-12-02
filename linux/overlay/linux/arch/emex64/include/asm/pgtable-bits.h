/* SPDX-License-Identifier: GPL-2.0 */

#ifndef _ASM_EMEX64_PGTABLE_BITS_H
#define _ASM_EMEX64_PGTABLE_BITS_H

#include <linux/const.h>

#define _PAGE_PRESENT		_BITUL(0)
#define _PAGE_USER			_BITUL(1)
#define _PAGE_DIRTY			_BITUL(2)
#define _PAGE_READ			_BITUL(3)
#define _PAGE_WRITE			_BITUL(4)
#define _PAGE_EXEC			_BITUL(5)
#define _PAGE_ACCESSED		_BITUL(6)
#define _PAGE_PROT_NONE		_BITUL(7)
#define _PAGE_MMIO			_BITUL(7)

#define _PAGE_PFN_SHIFT		8
#define _PAGE_TABLE			_PAGE_PRESENT

#define _PAGE_CHG_MASK		(~((1UL << _PAGE_PFN_SHIFT) - 1) | _PAGE_ACCESSED | _PAGE_DIRTY)

#define _PAGE_SWP_EXCLUSIVE	_BITUL(1)
#define __SWP_TYPE_SHIFT	8
#define __SWP_TYPE_BITS		5
#define __SWP_OFFSET_SHIFT	13

#endif /* _ASM_EMEX64_PGTABLE_BITS_H */
