#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O3")
#endif
#ifndef NDEBUG
#define NDEBUG 1  /* no debug dumps or asserts in the embedded build */
#endif
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include "correlator.h"
#include "../ecc/viterbi.h"
#include "../utils.h"

/* 4 rotations plus the same 4 with I and Q swapped: an OQPSK demodulator can lock in any of the 8 */
#define ROTATIONS 8
#define SYNC_BITS 52
#define SYNC_MASK 0x000FFFFFFFFFFFFFULL
#define SHORTCUT_THR 40   /* of SYNC_BITS */
static int _force_search;
void correlator_force_search(void) { _force_search = 1; }

static uint64_t hard_rotate_u64(uint64_t word, enum phase amount);
static inline int correlate_u64(uint64_t x, uint64_t y);

static uint64_t _syncwords[ROTATIONS];

void
correlator_init(uint64_t syncword)
{
	int i;

	for (i=0; i<ROTATIONS; i++) {
		_syncwords[i] = hard_rotate_u64(syncword, i & 3);
		_syncwords[i] = ((_syncwords[i] & 0x5555555555555555) << 1)
		              | ((_syncwords[i] & 0xAAAAAAAAAAAAAAAA) >> 1);
		if (i >= 4) {   /* I/Q swapped in the received stream */
			_syncwords[i] = ((_syncwords[i] & 0x5555555555555555) << 1)
			              | ((_syncwords[i] & 0xAAAAAAAAAAAAAAAA) >> 1);
		}
	}
}


int
correlate(enum phase *restrict best_phase, uint8_t *restrict hard_cadu, int len)
{
	enum phase phase;
	int ph;
	int corr, best_corr, best_offset;
	int i, j;
	uint64_t window;
	uint8_t tmp;

	best_corr = 0;
	best_offset = 0;
	*best_phase = PHASE_0;

	window = ((uint64_t)hard_cadu[0] << 56) |
		((uint64_t)hard_cadu[1] << 48) |
		((uint64_t)hard_cadu[2] << 40) |
		((uint64_t)hard_cadu[3] << 32) |
		((uint64_t)hard_cadu[4] << 24) |
		((uint64_t)hard_cadu[5] << 16) |
		((uint64_t)hard_cadu[6] << 8) |
		((uint64_t)hard_cadu[7] << 0);
	hard_cadu += 8;

	/* Prioritize offset 0, but only when it beats its neighbours: in OQPSK a
	 * pattern one bit off from the real sync still correlates well above the
	 * threshold, and accepting it would lock the decoder onto garbage. */
	{
		uint64_t w = window;
		int off0_corr = 0, near_corr = 0;
		enum phase off0_phase = PHASE_0;
		for (j=0; j<4; j++) {
			for (ph=0; ph<ROTATIONS; ph++) {
				phase = (enum phase)ph;
				corr = correlate_u64(_syncwords[phase], w);
				if (j == 0 && corr > off0_corr) { off0_corr = corr; off0_phase = phase; }
				if (j != 0 && corr > near_corr) near_corr = corr;
			}
			w = (w << 1) | ((hard_cadu[0] >> (7-j)) & 0x1);
		}
		if (!_force_search && off0_corr > SHORTCUT_THR && off0_corr > near_corr) {
			*best_phase = off0_phase;
			return 0;
		}
	}

	_force_search = 0;
	/* For each byte in the CADU */
	for (i=0; i<len-8; i++) {
		/* Fetch a byte from the CADU */
		tmp = *hard_cadu++;

		/* For each bit in the byte (can't do pairs because OQPSK symbols may be
		 * offset by one rather than two) */
		for (j=0; j<8; j++) {

			/* Take all possible rotations of the syncword into account */
			for (ph=0; ph<ROTATIONS; ph++) {
				phase = (enum phase)ph;
				corr = correlate_u64(_syncwords[phase], window);
				if (corr > best_corr) {
					best_corr = corr;
					best_offset = i*8 + j;
					*best_phase = phase;
				}
			}

			/* Advance window by one */
			window = (window << 1) | ((tmp >> (7-j)) & 0x1);
		}
	}

	return best_offset;
}


/* Static functions {{{ */
static uint64_t
hard_rotate_u64(uint64_t word, enum phase amount)
{
	const uint64_t i = word & 0xaaaaaaaaaaaaaaaa;
	const uint64_t q = word & 0x5555555555555555;

	switch (amount) {
		case PHASE_0:
			break;
		case PHASE_90:
			word = ((i ^ 0xaaaaaaaaaaaaaaaa) >> 1) | (q << 1);
			break;
		case PHASE_180:
			word = word ^ 0xffffffffffffffff;
			break;
		case PHASE_270:
			word = (i >> 1) | ((q ^ 0x5555555555555555) << 1);
			break;
		default:
			break;
	}

	return word;
}

static inline int
correlate_u64(uint64_t x, uint64_t y)
{
	int corr;
	/* The first 12 bits of the encoded sync word depend on the data before it: ignore them */
	uint64_t v = (x ^ y) & SYNC_MASK;

	corr = __builtin_popcountll(v);

	return SYNC_BITS - corr;
}
/* }}} */
