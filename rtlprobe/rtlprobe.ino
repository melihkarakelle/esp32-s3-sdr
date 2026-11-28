// RTL-SDR on the ESP32-S3 USB-OTG port: tuner bring-up + IQ throughput test.
// Serial commands (newline terminated):
//   f <Hz>     tune            r <Hz>   sample rate
//   g <n|a>    gain in 0.1 dB, a = auto
//   c <bytes>  capture IQ to PSRAM and dump it as binary: "CAP <n> <sum>\n" + data + "\nEND\n"
#include <Arduino.h>
#include "usbhost.h"
#include "src/rtl/rtl-sdr.h"

static rtlsdr_dev_t *sdr;
static volatile uint32_t rxBytes, rxPow, rxPowN;
static uint8_t *capBuf;
static volatile uint32_t capLen, capPos;
static volatile bool capturing;
static uint32_t rate = 250000, freq = 137900000;

static void onData(const uint8_t *d, int len) {
  rxBytes += len;
  uint32_t p = 0;
  for (int i = 0; i < len; i += 32) { int v = (int)d[i] - 127; p += v * v; }
  rxPow += p; rxPowN += (len + 31) / 32;
  if (capturing) {
    uint32_t n = min((uint32_t)len, capLen - capPos);
    memcpy(capBuf + capPos, d, n);
    capPos += n;
    if (capPos >= capLen) capturing = false;
  }
}

static void restartStream() {
  usbhost_stream_stop();
  rtlsdr_reset_buffer(sdr);
  usbhost_stream_start(onData);
}

void setup() {
  Serial.begin(921600);
  delay(300);
  Serial.printf("\n== rtlprobe == psram free %u\n", (unsigned)ESP.getFreePsram());
  if (!usbhost_begin()) { Serial.println("usb host init failed"); return; }
  Serial.println("waiting for dongle...");
  while (!usbhost_wait_device(5000)) Serial.println("...no device");
  uint32_t t = millis();
  int r = rtlsdr_open(&sdr, 0);
  Serial.printf("rtlsdr_open=%d in %lu ms, tuner type=%d\n", r, millis() - t, sdr ? (int)rtlsdr_get_tuner_type(sdr) : -1);
  if (r) return;
  int gains[40];
  int ng = rtlsdr_get_tuner_gains(sdr, gains);
  Serial.printf("gains(%d):", ng);
  for (int i = 0; i < ng; i++) Serial.printf(" %d", gains[i]);
  Serial.println();
  Serial.printf("set_sample_rate=%d (actual %u)\n", rtlsdr_set_sample_rate(sdr, rate), (unsigned)rtlsdr_get_sample_rate(sdr));
  Serial.printf("set_center_freq=%d\n", rtlsdr_set_center_freq(sdr, freq));
  Serial.printf("gain auto=%d\n", rtlsdr_set_tuner_gain_mode(sdr, 0));
  rtlsdr_reset_buffer(sdr);
  Serial.printf("stream start=%d\n", usbhost_stream_start(onData));
}

static void handleLine(char *l) {
  char c = l[0];
  long v = atol(l + 1);
  if (!sdr) return;
  if (c == 'm') {  // tune, settle, measure power for 100 ms
    int r = rtlsdr_set_center_freq(sdr, v);
    delay(80);
    rxPow = 0; rxPowN = 0;
    delay(100);
    uint32_t p = rxPow, n = rxPowN;
    Serial.printf("PWR %ld %.2f %d\n", v, n ? (float)p / n : -1.f, r);
  } else if (c == 's') { rtlsdr_reset_buffer(sdr); Serial.printf("stream start=%d\n", usbhost_stream_start(onData)); }
  else if (c == 'f') { freq = v; Serial.printf("freq %ld -> %d\n", v, rtlsdr_set_center_freq(sdr, v)); }
  else if (c == 'r') {
    usbhost_stream_stop();
    rate = v;
    Serial.printf("rate %ld -> %d (actual %u)\n", v, rtlsdr_set_sample_rate(sdr, v), (unsigned)rtlsdr_get_sample_rate(sdr));
    rtlsdr_reset_buffer(sdr);
    usbhost_stream_start(onData);
  } else if (c == 'g') {
    if (strchr(l, 'a')) Serial.printf("gain auto -> %d\n", rtlsdr_set_tuner_gain_mode(sdr, 0));
    else { rtlsdr_set_tuner_gain_mode(sdr, 1); Serial.printf("gain %ld -> %d\n", v, rtlsdr_set_tuner_gain(sdr, v)); }
  } else if (c == 'c') {
    if (capBuf) free(capBuf);
    capBuf = (uint8_t *)ps_malloc(v);
    if (!capBuf) { Serial.println("no memory"); return; }
    capLen = v; capPos = 0; capturing = true;
    uint32_t t0 = millis();
    while (capturing && millis() - t0 < 60000) delay(5);
    uint32_t ms = millis() - t0, sum = 0;
    for (uint32_t i = 0; i < capPos; i++) sum += capBuf[i];
    Serial.printf("CAP %u %u %u\n", (unsigned)capPos, (unsigned)sum, (unsigned)ms);
    for (uint32_t i = 0; i < capPos; i += 1024) Serial.write(capBuf + i, min((uint32_t)1024, capPos - i));
    Serial.print("\nEND\n");
    free(capBuf); capBuf = nullptr;
  }
}

void loop() {
  static char line[48];
  static int ll = 0;
  static uint32_t last = 0;
  static bool quiet = false;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { line[ll] = 0; if (ll) { if (line[0] == 'q') quiet = !quiet; else handleLine(line); } ll = 0; }
    else if (ll < 46) line[ll++] = ch;
  }
  if (millis() - last >= 1000) {
    uint32_t dt = millis() - last; last = millis();
    uint32_t b = rxBytes; rxBytes = 0;
    uint32_t p = rxPow, n = rxPowN; rxPow = 0; rxPowN = 0;
    if (sdr && !quiet)
      Serial.printf("STAT %u B/s (want %u) pow %.1f err %u%s\n", (unsigned)((uint64_t)b * 1000 / dt), (unsigned)(rate * 2),
                    n ? (float)p / n : 0.f, (unsigned)usbXferErrors, usbhost_gone() ? " GONE" : "");
  }
  delay(2);
}
