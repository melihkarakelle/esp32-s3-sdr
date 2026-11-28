#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O3")
#endif
#ifndef NDEBUG
#define NDEBUG 1  /* no debug dumps or asserts in the embedded build */
#endif
#include <math.h>
#include "pll.h"
#include "../utils.h"
#include "sincos.h"
#define TWO_PI_F 6.283185307f
#define SIN_TABLE 1024
static float _sin_table[SIN_TABLE + SIN_TABLE/4 + 1];
/* sine and cosine of -phase, phase in [0, 2pi) */
static inline void nco(float phase, float *sine, float *cosine)
{
	const int idx = (int)(phase * (SIN_TABLE / TWO_PI_F)) & (SIN_TABLE - 1);
	*sine = -_sin_table[idx];
	*cosine = _sin_table[idx + SIN_TABLE/4];
}

#define FREQ_MAX 0.3f
#define ERR_POLE 0.001f
#define M_1_SQRT2 0.7071067811865475f


static void update_estimate(float error);
static void update_alpha_beta(float damp, float bw);
static float compute_error(float re, float im);
static float lut_tanh(float x);

static float _freq, _phase;
static float _alpha, _beta;
static float _lut_tanh[32];
static float _err;
static int _locked, _locked_once;
static float _bw;
static float _fmax;

void
pll_init(float bw, int oqpsk, float freq_max)
{
	int i;

	/* Use default if freq_max is negative, use 1 if freq_max > 1 */
	if (freq_max < 0) freq_max = FREQ_MAX;
	else freq_max = MIN(1.0f, freq_max);

	_freq = 0;
	_phase = 0;
	_locked = _locked_once = 0;
	_err = 1000;
	_bw = bw;
	_fmax = (oqpsk ? freq_max/2 : freq_max);

	for (i=0; i<(int)LEN(_sin_table); i++) {
		_sin_table[i] = (float)sin(2*M_PI*i/SIN_TABLE);
	}
	for (i=0; i<(int)LEN(_lut_tanh); i++) {
		_lut_tanh[i] = (float)tanh(i-16);
	}
	update_alpha_beta(M_1_SQRT2, bw);
}

float pll_get_freq() { return _freq; }
void pll_set_freq(float freq) { _freq = MAX(-_fmax, MIN(_fmax, freq)); }
float pll_get_err() { return _err; }
int pll_get_locked() { return _locked; }
int pll_did_lock_once() { return _locked_once; }

float complex
pll_mix(float complex sample)
{
	float sine, cosine;
	nco(_phase, &sine, &cosine);
	const float re = crealf(sample);
	const float im = cimagf(sample);

	/* Mix sample */
	sample = (re*cosine - im*sine) + I*(re*sine + im*cosine);
	_phase += _freq;            /* Advance phase based on frequency */
	if (_phase >= TWO_PI_F) _phase -= TWO_PI_F;
	else if (_phase < 0) _phase += TWO_PI_F;

	return sample;
}

float
pll_mix_i(float complex sample)
{
	float sine, cosine;
	nco(_phase, &sine, &cosine);
	const float re = crealf(sample);
	const float im = cimagf(sample);
	float result;

	/* Mix sample (real part only) */
	result = re*cosine - im*sine;
	_phase += _freq;            /* Advance phase based on frequency */
	if (_phase >= TWO_PI_F) _phase -= TWO_PI_F;
	else if (_phase < 0) _phase += TWO_PI_F;

	return result;
}

float
pll_mix_q(float complex sample)
{
	float sine, cosine;
	nco(_phase, &sine, &cosine);
	const float re = crealf(sample);
	const float im = cimagf(sample);
	float result;

	result = re*sine + im*cosine;
	_phase += _freq;            /* Advance phase based on frequency */
	if (_phase >= TWO_PI_F) _phase -= TWO_PI_F;
	else if (_phase < 0) _phase += TWO_PI_F;

	return result;
}

void
pll_update_estimate(float i, float q)
{
	float error;
	error = compute_error(i, q);

	update_estimate(error);
}

/* Static functions {{{ */
static void
update_estimate(float error)
{
	static int updown = 1;
	_phase += _alpha*error;
	while (_phase >= TWO_PI_F) _phase -= TWO_PI_F;
	while (_phase < 0) _phase += TWO_PI_F;
	_freq += _beta*error;

	/* Lock detection */
	_err = _err*(1-ERR_POLE) + fabsf(error)*ERR_POLE;
	if (_err < 85 && !_locked) {
		_locked = 1;
		_locked_once = 1;
	} else if (_err > 105 && _locked) {
		_locked = 0;
	}

	/* If unlocked, scan the frequency range up and down */
	/* No blind frequency sweep here: acquisition is done by acq.c, which sets the
	 * frequency through pll_set_freq(). The sweep could settle on a wrong frequency. */
	(void)updown;
	updown = (_freq >= _fmax) ? -1 : (_freq <= -_fmax) ? 1 : updown;
	_freq = MAX(-_fmax, MIN(_fmax, _freq));

}

static void
update_alpha_beta(float damp, float bw)
{
	float denom;

	denom = (1 + 2*damp*bw + bw*bw);
	_alpha = 4*damp*bw/denom;
	_beta = 4*bw*bw/denom;
}

static float
compute_error(float re, float im)
{
	float err;

	err = lut_tanh(re) * im -
	      lut_tanh(im) * re;

	return err;
}

float
lut_tanh(float val)
{
	if (val > 15) return 1;
	if (val < -16) return -1;
	return _lut_tanh[(int)val+16];
}
/* }}} */
