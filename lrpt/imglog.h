/* Compact log of image source packets (APID 64-69), decoded later in the browser.
 * Record: u16 n (LE, bytes that follow) | u8 apid | u16 seq (LE) | u32 ms of day (LE) | segment (n-7 bytes:
 * mcu number, 2 scan header bytes, 3 segment header bytes (last = JPEG quality), Huffman data). */
#pragma once
#include <stdint.h>
#include "decode/protocol/mpdu.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Returns the record size written to dst, or 0 if the packet is not image data or does not fit. */
int imglog_record(Mpdu *m, uint8_t *dst, int cap);
#ifdef __cplusplus
}
#endif
