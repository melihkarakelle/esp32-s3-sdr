#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O3")
#endif
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "acq.h"

#define N 2048
#define LOGN 11
#define SEARCH_HZ 12000.f   /* |2*df| range searched: carrier offset up to +-6 kHz */

/* 44 KB of work arrays: allocated at init rather than static, so an MCU build can keep them out
 * of its scarce internal RAM (large allocations go to external RAM there). */
static float *_re, *_im, *_pow, *_win, *_cos, *_sin;
static unsigned short *_rev;
static int _fill, _blocks, _blocks_per_est, _skip, _skip_left;
static float _fs, _rs, _freq, _conf;
static float complex _dc;

static void fft(void) {
	for (int i = 0; i < N; i++) {
		int j = _rev[i];
		if (j > i) { float t = _re[i]; _re[i] = _re[j]; _re[j] = t; t = _im[i]; _im[i] = _im[j]; _im[j] = t; }
	}
	for (int len = 2; len <= N; len <<= 1) {
		int half = len >> 1, step = N / len;
		for (int i = 0; i < N; i += len)
			for (int k = 0; k < half; k++) {
				float wr = _cos[k * step], wi = -_sin[k * step];
				int a = i + k, b = a + half;
				float tr = _re[b] * wr - _im[b] * wi, ti = _re[b] * wi + _im[b] * wr;
				_re[b] = _re[a] - tr; _im[b] = _im[a] - ti;
				_re[a] += tr; _im[a] += ti;
			}
	}
}

void acq_init(float samplerate, float symrate, int blocks_per_estimate, int skip_blocks) {
	_fs = samplerate; _rs = symrate;
	_blocks_per_est = blocks_per_estimate; _skip = skip_blocks;
	_fill = _blocks = _skip_left = 0; _freq = 0; _conf = 0; _dc = 0;
	if (!_re) {
		_re = malloc(N * sizeof(float)); _im = malloc(N * sizeof(float)); _pow = malloc(N * sizeof(float));
		_win = malloc(N * sizeof(float)); _cos = malloc(N / 2 * sizeof(float)); _sin = malloc(N / 2 * sizeof(float));
		_rev = malloc(N * sizeof(unsigned short));
	}
	memset(_pow, 0, N * sizeof(float));
	for (int i = 0; i < N / 2; i++) { _cos[i] = cosf(2 * (float)M_PI * i / N); _sin[i] = sinf(2 * (float)M_PI * i / N); }
	for (int i = 0; i < N; i++) {
		_win[i] = 0.5f - 0.5f * cosf(2 * (float)M_PI * i / N);
		int r = 0;
		for (int b = 0; b < LOGN; b++) if (i & (1 << b)) r |= 1 << (LOGN - 1 - b);
		_rev[i] = r;
	}
}

static void estimate(void) {
	const float bin = _fs / N;
	const float kc = _rs / bin;                    /* line position for df = 0 */
	const int span = (int)(SEARCH_HZ / bin);
	const int k0 = (int)(kc + 0.5f);
	float best = 0, sum = 0, sm1 = 0, sp1 = 0;
	int bi = 0, cnt = 0;
	float prev = 0, cur = 0, next;
	for (int d = -span; d <= span + 1; d++) {
		/* upper line near +Rs + 2df, lower line near -Rs + 2df (same df, 2*Rs apart) */
		float ku = kc + d, kl = -kc + d;
		int iu = ((int)floorf(ku + 0.5f) % N + N) % N, il = ((int)floorf(kl + 0.5f) % N + N) % N;
		next = _pow[iu] + _pow[il];
		if (d > -span) {   /* cur is the score for offset d-1 */
			sum += cur; cnt++;
			if (cur > best && d - 1 > -span) { best = cur; bi = d - 1; sm1 = prev; sp1 = next; }
		}
		prev = cur; cur = next;
	}
	(void)k0;
	float frac = 0, den = sm1 - 2 * best + sp1;
	if (den < 0) frac = 0.5f * (sm1 - sp1) / den;
	/* the lines sit at round(kc + d): the rounding of kc is a fixed bias to remove */
	float kround = floorf(kc + 0.5f) - kc;
	_freq = (bi + frac + kround) * bin / 2;
	float mean = (sum - best - sm1 - sp1) / (cnt > 3 ? cnt - 3 : 1);
	_conf = mean > 0 ? best / mean : 0;
	memset(_pow, 0, N * sizeof(float));
}

int acq_feed(float complex s) {
	if (_skip_left > 0) {
		if (++_fill >= N) { _fill = 0; _skip_left--; }
		return 0;
	}
	_dc += 0.0005f * (s - _dc);
	s -= _dc;
	const float a = crealf(s), b = cimagf(s);   /* s squared, written out (complex multiply is slow on MCUs) */
	_re[_fill] = (a * a - b * b) * _win[_fill];
	_im[_fill] = (2 * a * b) * _win[_fill];
	if (++_fill < N) return 0;
	_fill = 0;
	fft();
	for (int i = 0; i < N; i++) _pow[i] += _re[i] * _re[i] + _im[i] * _im[i];
	if (++_blocks < _blocks_per_est) return 0;
	_blocks = 0;
	_skip_left = _skip;
	estimate();
	return 1;
}

float acq_freq(void) { return _freq; }
float acq_confidence(void) { return _conf; }
