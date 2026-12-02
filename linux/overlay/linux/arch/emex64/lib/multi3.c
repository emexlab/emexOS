/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/export.h>
#include <linux/types.h>

typedef unsigned int u128 __attribute__((mode(TI)));

u128 __multi3(u128 a, u128 b);

u128 __multi3(u128 a, u128 b)
{
	u64 al = a, ah = a >> 64, bl = b, bh = b >> 64;
	u64 a0 = (u32)al, a1 = al >> 32, b0 = (u32)bl, b1 = bl >> 32;
	u64 p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0, p11 = a1 * b1;
	u64 mid = (p00 >> 32) + (u32)p01 + (u32)p10;
	u64 lo = (mid << 32) | (u32)p00;
	u64 hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32) + ah * bl + al * bh;
	return ((u128)hi << 64) | lo;
}
EXPORT_SYMBOL(__multi3);
