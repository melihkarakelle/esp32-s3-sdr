/* Host test: u8 IQ file -> rx (acquisition + OQPSK demod) -> soft symbols -> CADU decode.
 * usage: lrpt_host <iq.u8> [samplerate=250000] [rrc_order=32] [interp=5] [soft_out|x] [pll_bw=1] [image_log] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "../rx.h"
#include "../decode/decode.h"
#include "../decode/protocol/mpdu.h"
#include "../imglog.h"

static int8_t *soft;
static size_t soft_len, soft_pos;
static int read_soft(int8_t *dst, size_t len) {
	if (soft_pos + len > soft_len) return 0;
	memcpy(dst, soft + soft_pos, len);
	soft_pos += len;
	return 1;
}
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }

int main(int argc, char **argv) {
	if (argc < 2) return 1;
	int fs = argc > 2 ? atoi(argv[2]) : 250000;
	int order = argc > 3 ? atoi(argv[3]) : 32;
	int interp = argc > 4 ? atoi(argv[4]) : 5;
	float pll_bw = argc > 6 ? atof(argv[6]) : 1;
	FILE *f = fopen(argv[1], "rb");
	if (!f) return 1;
	fseek(f, 0, SEEK_END); long n = ftell(f) / 2; fseek(f, 0, SEEK_SET);
	uint8_t *iq = malloc(n * 2);
	if (fread(iq, 2, n, f) != (size_t)n) return 1;
	fclose(f);
	soft = malloc(n);

	rx_init(fs, order, interp, pll_bw);
	double t0 = now();
	long unlocked = 0, chunks = 0;
	for (long i = 0; i < n; i += 4096) {
		int m = n - i < 4096 ? n - i : 4096;
		soft_len += rx_feed(iq + 2 * i, m, soft + soft_len);
		chunks++; if (!rx_locked()) unlocked++;
		if (getenv("TRACE") && chunks % 180 == 0)
			fprintf(stderr, "t=%5.1fs carrier %+6.0f Hz acq %+6.0f Hz conf %4.1f locked %d err %.0f\n", i / (double)fs, rx_carrier_hz(), rx_acq_hz(), rx_acq_conf(), rx_locked(), rx_lock_err());
	}
	double t1 = now(), secs = (double)n / fs;
	printf("demod: %.1f s in %.3f s (%.0fx realtime), carrier %+.0f Hz, unlocked %.0f%% of the time\n", secs, t1 - t0, secs / (t1 - t0), rx_carrier_hz(), 100.0 * unlocked / chunks);
	if (argc > 5 && strcmp(argv[5], "x")) { FILE *o = fopen(argv[5], "wb"); fwrite(soft, 1, soft_len, o); fclose(o); }

	decode_init(0, 0);
	static Mpdu mpdu;
	int bad = 0, good = 0, mpdus = 0, rs_sum = 0;
	uint32_t seq = 0xFFFFFFFF;
	FILE *imgf = argc > 7 ? fopen(argv[7], "wb") : NULL;
	int imgrec = 0;
	DecoderState st;
	t0 = now();
	while ((st = decode_soft_cadu(&mpdu, read_soft)) != EOF_REACHED) {
		if (st == STATS_ONLY) bad++;
		if (st == MPDU_READY) {
			mpdus++;
			static uint8_t rec[2100];
			int n = imglog_record(&mpdu, rec, sizeof rec);
			if (n && imgf) { fwrite(rec, 1, n, imgf); imgrec++; }
		}
		if (decode_get_rs() >= 0 && decode_get_vcdu_seq() != seq) { seq = decode_get_vcdu_seq(); good++; rs_sum += decode_get_rs(); }
	}
	t1 = now();
	printf("decode: %.3f s (%.0fx realtime), frames ok %d, failed %d, rs corrections %d, mpdus %d\n", t1 - t0, secs / (t1 - t0), good, bad, rs_sum, mpdus);
	if (imgf) { fclose(imgf); printf("image log: %d packets -> %s\n", imgrec, argv[7]); }
	return 0;
}
