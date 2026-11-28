/* Meteor-M2 LRPT receiver front half: u8 IQ samples in, 8-bit soft symbols (I,Q pairs) out.
 * Wraps the OQPSK demodulator and the coarse carrier acquisition. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
void rx_init(int samplerate, int rrc_order, int interp, float pll_bw);
/* Process n IQ samples (2n bytes). Writes soft bytes to out (room for at least n bytes), returns count. */
int rx_feed(const uint8_t *iq, int n, int8_t *out);
float rx_carrier_hz(void);   /* current carrier offset tracked by the PLL */
float rx_acq_hz(void);       /* last coarse estimate */
float rx_acq_conf(void);     /* > RX_SIGNAL_CONF means a Meteor-like signal is present */
int rx_locked(void);
float rx_lock_err(void);
#define RX_SIGNAL_CONF 2.4f
#ifdef __cplusplus
}
#endif
