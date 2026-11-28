#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O3")
#endif
#ifndef NDEBUG
#define NDEBUG 1  /* no debug dumps or asserts in the embedded build */
#endif
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "utils.h"

#ifndef VERSION
#define VERSION "(unknown version)"
#endif

void
soft_to_hard(uint8_t *restrict hard, int8_t *restrict soft, int len)
{
	int i;

	assert(!(len & 0x7));

	while (len > 0) {
		*hard = 0;

		for (i=7; i>=0; i--) {
			*hard |= (*soft < 0) << i;
			soft++;
		}

		hard++;
		len -= 8;
	}
}

void
soft_derotate(int8_t *soft, int len, enum phase phase)
{
	int8_t tmp;

	/* Prevent overflows when changing sign */
	for (int i=0; i<len; i++){
		soft[i] = MAX(-127, soft[i]);
	}

	if (phase >= PHASE_INV_0) {
		/* I/Q swapped: swap back, then undo the rotation */
		for (int i=0; i+1<len; i+=2) {
			tmp = soft[i];
			soft[i] = soft[i+1];
			soft[i+1] = tmp;
		}
		phase = (enum phase)(phase - PHASE_INV_0);
	}
	switch (phase) {
		case PHASE_0:
			break;
		case PHASE_270:
			/* (x, y) -> (-y, x) */
			for (; len>0; len-=2) {
				tmp = *soft;
				*soft = -*(soft+1);
				*(soft+1) = tmp;
				soft += 2;
			}
			break;
		case PHASE_180:
			/* (x, y) -> (-x, -y) */
			for (; len>0; len--) {
				*soft = -*soft;
				soft++;
			}
			break;
		case PHASE_90:
			/* (x, y) -> (y, -x) */
			for (; len>0; len-=2) {
				tmp = *soft;
				*soft = *(soft+1);
				*(soft+1) = -tmp;
				soft += 2;
			}
			break;
		default:
			assert(0);
			break;
	}
}

int
count_ones(uint64_t v) {
	int count;
	for (count = 0; v; count++) {
		v &= v-1;
	}
	return count;
}

uint32_t
read_bits(const uint8_t *src, int offset_bits, int bitcount)
{
	uint64_t ret = 0;

	src += (offset_bits / 8);
	offset_bits %= 8;

	ret = (*src++) & ((1<<(8-offset_bits))-1);
	bitcount -= (8-offset_bits);

	while (bitcount > 0) {
		ret = ret << 8 | *src++;
		bitcount -= 8;
	}

	ret >>= -bitcount;
	return ret;
}

