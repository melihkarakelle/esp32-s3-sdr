/* Coarse carrier acquisition for OQPSK: squaring the signal produces two spectral lines at
 * 2*df +- symbol_rate, so their position gives the carrier offset df without needing lock. */
#pragma once
#include <complex.h>
void acq_init(float samplerate, float symrate, int blocks_per_estimate, int skip_blocks);
/* Feed one input sample. Returns 1 when a new estimate is available. */
int acq_feed(float complex s);
float acq_freq(void);        /* carrier offset in Hz */
float acq_confidence(void);  /* line strength over the search-band average; noise alone gives about 1.5 */
