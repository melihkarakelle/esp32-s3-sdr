#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("O3")
#endif
#include <complex.h>
#include <math.h>
#include "rx.h"
#include "acq.h"
#include "demod/demod.h"

#define STEER_HZ 120.f   /* PLL further than this from the coarse estimate gets moved onto it */
static float _hz_per_unit;

void rx_init(int samplerate, int rrc_order, int interp, float pll_bw) {
	/* freq_max 0.6 -> about +-6.9 kHz, covers Doppler plus tuner error */
	demod_init(pll_bw, SYM_BW, samplerate, SYM_RATE, interp, rrc_order, 1, 0.6f);
	acq_init(samplerate, SYM_RATE, 12, 52);   /* 12 blocks of 2048 in, 52 skipped: one estimate per ~0.5 s, 19% duty */
	_hz_per_unit = 2 * SYM_RATE / (2 * (float)M_PI);   /* PLL frequency is in rad per half symbol */
}

int rx_feed(const uint8_t *iq, int n, int8_t *out) {
	int cnt = 0;
	for (int i = 0; i < n; i++) {
		float complex s = (iq[2 * i] - 127.4f) + I * (iq[2 * i + 1] - 127.4f);
		if (acq_feed(s) && acq_confidence() > RX_SIGNAL_CONF) {
			float est = acq_freq();
			if (!pll_get_locked() || fabsf(est - rx_carrier_hz()) > STEER_HZ) pll_set_freq(est / _hz_per_unit);
		}
		if (demod_oqpsk(&s)) {
			float a = crealf(s) / 2, b = cimagf(s) / 2;
			out[cnt++] = a > 127 ? 127 : a < -127 ? -127 : (int8_t)a;
			out[cnt++] = b > 127 ? 127 : b < -127 ? -127 : (int8_t)b;
		}
	}
	return cnt;
}

float rx_carrier_hz(void) { return pll_get_freq() * _hz_per_unit; }
float rx_acq_hz(void) { return acq_freq(); }
float rx_acq_conf(void) { return acq_confidence(); }
int rx_locked(void) { return pll_get_locked(); }
float rx_lock_err(void) { return pll_get_err(); }
