#include <Arduino.h>
#include <freertos/stream_buffer.h>
#include <freertos/idf_additions.h>
#include "shared.h"
#include "lrpt_task.h"
extern "C" {
#include "src/lrpt/rx.h"
#include "src/lrpt/decode/decode.h"
#include "src/lrpt/decode/protocol/mpdu.h"
#include "src/lrpt/imglog.h"
}

LrptStats lrpt;
static StreamBufferHandle_t softBuf;
static TaskHandle_t demodHandle, decodeHandle;
static volatile bool running;
static volatile uint32_t demodBusyUs, decodeWaitUs;
static uint32_t statT0, decodeWait0, demodBusy0;
static uint8_t *imgBuf;
static uint32_t imgCap;
static volatile uint32_t imgLen;

#define CHUNK 2048  // IQ samples per demod call

static void demodTask(void *) {
  static uint8_t iq[2 * CHUNK];
  static int8_t soft[2 * CHUNK];
  uint32_t rd = wtotal & ~1u;
  for (;;) {
    if (!running) { vTaskDelay(pdMS_TO_TICKS(50)); rd = wtotal & ~1u; continue; }
    uint32_t avail = wtotal - rd;
    if (avail < 2 * CHUNK) { vTaskDelay(1); continue; }
    if (avail > RING - 65536) { rd = wtotal & ~1u; lrpt.overruns++; continue; }  // fell behind: skip ahead
    uint32_t r = rd & (RING - 1), first = min((uint32_t)(2 * CHUNK), RING - r);
    memcpy(iq, ring + r, first);
    if (first < 2 * CHUNK) memcpy(iq + first, ring, 2 * CHUNK - first);
    rd += 2 * CHUNK;
    uint32_t t0 = micros();
    int n = rx_feed(iq, CHUNK, soft);
    demodBusyUs += micros() - t0;
    // Nothing that looks like the satellite: do not feed the frame decoder (it would search noise at full CPU)
    if (!rx_locked() && rx_acq_conf() < RX_SIGNAL_CONF) continue;
    if (n > 0 && xStreamBufferSend(softBuf, soft, n, 0) != (size_t)n) lrpt.softDropped++;
  }
}

static int readSoft(int8_t *dst, size_t len) {
  size_t got = 0;
  uint32_t t0 = micros();
  while (got < len) got += xStreamBufferReceive(softBuf, dst + got, len - got, pdMS_TO_TICKS(100));
  decodeWaitUs += micros() - t0;
  return 1;
}

static void decodeTask(void *) {
  static Mpdu mpdu;
  uint32_t seq = 0;  // the decoder reports counter 0 before its first frame
  for (;;) {
    DecoderState st = decode_soft_cadu(&mpdu, readSoft);
    if (st == STATS_ONLY) lrpt.framesBad++;
    if (st == MPDU_READY) {
      lrpt.mpdus++;
      if (imgBuf) {
        int n = imglog_record(&mpdu, imgBuf + imgLen, imgCap - imgLen);
        if (n) { imgLen += n; lrpt.imgBytes = imgLen; lrpt.imgPackets++; }
        else if (imgCap - imgLen < 2100) lrpt.imgFull = true;
      }
    }
    if (st != STATS_ONLY && decode_get_rs() >= 0 && decode_get_vcdu_seq() != seq) {
      seq = decode_get_vcdu_seq();
      lrpt.framesOk++;
      lrpt.rsFixed += decode_get_rs();
    }
  }
}

void lrpt_enable(bool on) {
  if (on && !softBuf) {
    // soft-symbol FIFO in PSRAM (internal RAM is too scarce for 64 KB next to Wi-Fi)
    static StaticStreamBuffer_t sbMem;
    uint8_t *store = (uint8_t *)ps_malloc(65536 + 1);
    softBuf = store ? xStreamBufferCreateStatic(65536, 1, store, &sbMem) : nullptr;
    // image packet log: a 14-minute pass is about 5 MB
    for (imgCap = 5 * 1024 * 1024; imgCap >= 1024 * 1024 && !(imgBuf = (uint8_t *)ps_malloc(imgCap)); imgCap -= 1024 * 1024) {}
    if (!softBuf) { Serial.println("lrpt: no memory"); return; }
    rx_init(rate, 8, 2, 1);
    decode_init(0, 0);
    // demod next to the Arduino loop on core 1, frame decoding on core 0 below USB and Wi-Fi
    // stacks in PSRAM: internal RAM is nearly used up by Wi-Fi, USB and the static DSP buffers
    xTaskCreatePinnedToCoreWithCaps(demodTask, "lrpt_demod", 16384, nullptr, 2, &demodHandle, 1, MALLOC_CAP_SPIRAM);  // above loop(): samples must not be skipped
    xTaskCreatePinnedToCoreWithCaps(decodeTask, "lrpt_decode", 16384, nullptr, 2, &decodeHandle, 0, MALLOC_CAP_SPIRAM);
    Serial.printf("lrpt: started, tasks %s, free heap %u\n", demodHandle && decodeHandle ? "ok" : "FAILED", (unsigned)ESP.getFreeHeap());
  }
  if (on && !running) { imgLen = 0; lrpt.imgBytes = lrpt.imgPackets = 0; lrpt.imgFull = false; lrpt.imgGen++;  // new pass, new image
    lrpt.framesOk = lrpt.framesBad = lrpt.rsFixed = lrpt.mpdus = lrpt.overruns = lrpt.softDropped = 0; }
  running = on;
  lrpt.enabled = on;
}

const uint8_t *lrpt_image(uint32_t *len, uint32_t *generation) {
  *len = imgLen; *generation = lrpt.imgGen;
  return imgBuf;
}

void lrpt_tick() {
  uint32_t now = micros(), dt = now - statT0;
  if (dt < 900000) return;
  uint32_t busy = demodBusyUs, wait = decodeWaitUs;
  lrpt.demodLoad = (uint64_t)(busy - demodBusy0) * 100 / dt;
  uint32_t w = wait - decodeWait0;
  lrpt.decodeLoad = running ? (w >= dt ? 0 : (uint64_t)(dt - w) * 100 / dt) : 0;
  demodBusy0 = busy; decodeWait0 = wait; statT0 = now;
  static uint32_t ok0, bad0;
  lrpt.okRecent = lrpt.framesOk - ok0; lrpt.badRecent = lrpt.framesBad - bad0;
  ok0 = lrpt.framesOk; bad0 = lrpt.framesBad;
  if (demodHandle) lrpt.stackFree = min(uxTaskGetStackHighWaterMark(demodHandle), uxTaskGetStackHighWaterMark(decodeHandle));
  if (softBuf) {
    lrpt.locked = rx_locked();
    lrpt.carrierHz = rx_carrier_hz();
    lrpt.acqHz = rx_acq_hz();
    lrpt.acqConf = rx_acq_conf();
  }
}
