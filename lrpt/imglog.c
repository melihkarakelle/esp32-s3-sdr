#include <string.h>
#include "imglog.h"

int imglog_record(Mpdu *m, uint8_t *dst, int cap) {
	const int apid = mpdu_apid(m);
	if (apid < 64 || apid > 69) return 0;
	const int seglen = (int)mpdu_len(m) - (int)sizeof(Timestamp);
	if (seglen < 7 || seglen > (int)sizeof(McuSegment)) return 0;
	const int n = 7 + seglen;
	if (n + 2 > cap) return 0;
	const uint32_t ms = mpdu_ms(m);
	const uint16_t seq = mpdu_seq(m);
	dst[0] = n & 0xFF; dst[1] = n >> 8;
	dst[2] = apid;
	dst[3] = seq & 0xFF; dst[4] = seq >> 8;
	dst[5] = ms & 0xFF; dst[6] = (ms >> 8) & 0xFF; dst[7] = (ms >> 16) & 0xFF; dst[8] = ms >> 24;
	memcpy(dst + 9, &m->data.mcu, seglen);
	return n + 2;
}
