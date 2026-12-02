/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/export.h>
#include <linux/linkage.h>

	.text

ENTRY(memcpy)
	cpym r0, r1, r2
	mov rr, r0
	ret
END(memcpy)
EXPORT_SYMBOL(memcpy)

ENTRY(memmove)
	movm r0, r1, r2
	mov rr, r0
	ret
END(memmove)
EXPORT_SYMBOL(memmove)

ENTRY(memset)
	setm r0, r1, r2
	mov rr, r0
	ret
END(memset)
EXPORT_SYMBOL(memset)
