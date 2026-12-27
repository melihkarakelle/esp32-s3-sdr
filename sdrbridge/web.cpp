// Built-in web UI: spectrum computed on the board, streamed to the browser, plus tuning controls.
//   GET /            the page
//   GET /state       JSON status
//   GET /set?f=<Hz>&g=<0.1 dB|a>&r=<Hz>&p=<ppmV>   change settings, returns JSON status
//   GET /stream      endless binary stream of spectrum frames (16-byte header + NFFT bytes)
#include <Arduino.h>
#include <WiFi.h>
#include <lwip/sockets.h>
#include "shared.h"
#include "lrpt_task.h"
#include "pass_sched.h"
#include "wifisetup.h"
#include <FFat.h>
#include "page.h"

#define NFFT 1024
#define AVG 6          // FFTs averaged per frame
#define FRAME (16 + NFFT)

static float cs[NFFT / 2], sn[NFFT / 2], win[NFFT], re[NFFT], im[NFFT], acc[NFFT];
static uint16_t rev[NFFT];
static uint8_t raw[2 * NFFT];
static uint8_t frames[2][FRAME];
static volatile uint8_t cur;
static volatile uint32_t seq;
static volatile int streamClients;
volatile float centreSnr;

static void fft() {
  for (int i = 0; i < NFFT; i++) {
    int j = rev[i];
    if (j > i) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
  }
  for (int len = 2; len <= NFFT; len <<= 1) {
    int half = len >> 1, step = NFFT / len;
    for (int i = 0; i < NFFT; i += len)
      for (int k = 0; k < half; k++) {
        float wr = cs[k * step], wi = -sn[k * step];
        int a = i + k, b = a + half;
        float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
        re[b] = re[a] - tr; im[b] = im[a] - ti;
        re[a] += tr; im[a] += ti;
      }
  }
}

static void specTask(void *) {
  int n = 0;
  uint32_t lastW = 0;
  // 0 dBFS = full-scale sine (amplitude 127) through the Hann window (coherent gain 0.5)
  const float ref = (127.f * NFFT * 0.5f) * (127.f * NFFT * 0.5f);
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(8));
    // Meteor mode: the spectrum is only computed while a browser is actually watching it
    if (lrpt.enabled && !streamClients) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }
    uint32_t w = wtotal;
    if (!ring || w - lastW < 2 * NFFT) continue;  // no fresh samples
    lastW = w;
    uint32_t start = (w - 2 * NFFT) & ~1u & (RING - 1);
    uint32_t first = min((uint32_t)(2 * NFFT), RING - start);
    memcpy(raw, ring + start, first);
    if (first < 2 * NFFT) memcpy(raw + first, ring, 2 * NFFT - first);
    float mi = 0, mq = 0;
    for (int i = 0; i < NFFT; i++) { mi += raw[2 * i]; mq += raw[2 * i + 1]; }
    mi /= NFFT; mq /= NFFT;
    for (int i = 0; i < NFFT; i++) { re[i] = (raw[2 * i] - mi) * win[i]; im[i] = (raw[2 * i + 1] - mq) * win[i]; }
    fft();
    for (int i = 0; i < NFFT; i++) acc[i] += re[i] * re[i] + im[i] * im[i];
    if (++n < AVG) continue;
    n = 0;
    uint8_t *f = frames[cur ^ 1];
    uint32_t s = seq + 1;
    f[0] = 'S'; f[1] = 'P'; f[2] = NFFT & 255; f[3] = NFFT >> 8;
    memcpy(f + 4, &freq, 4); memcpy(f + 8, &rate, 4);
    int16_t g = gainTenth; memcpy(f + 12, &g, 2);
    f[14] = s & 255; f[15] = (s >> 8) & 255;
    for (int k = 0; k < NFFT; k++) {
      int idx = (k + NFFT / 2) & (NFFT - 1);  // -fs/2 .. +fs/2
      float db = 10.f * log10f(acc[idx] / (AVG * ref) + 1e-20f);
      int v = (int)((db + 120.f) * 2.f + 0.5f);  // 0.5 dB steps from -120 dBFS
      f[16 + k] = v < 0 ? 0 : v > 255 ? 255 : v;
      acc[idx] = 0;
    }
    // signal at the centre: strongest bin within +-10 kHz (DC bins excluded) against the median of the whole span
    uint16_t hist[256] = {0};
    for (int k = 0; k < NFFT; k++) hist[f[16 + k]]++;
    int med = 0;
    for (int c = 0; med < 255 && (c += hist[med]) < NFFT / 2; med++) {}
    int pk = 0, half = (int)(10000.f * NFFT / rate);
    for (int k = NFFT / 2 - half; k <= NFFT / 2 + half; k++)
      if (abs(k - NFFT / 2) > 2 && f[16 + k] > pk) pk = f[16 + k];
    centreSnr = (pk - med) / 2.f;
    cur ^= 1;
    seq = s;
  }
}

struct Http {
  WiFiClient c;
  uint8_t mode;  // 0 free, 1 reading request, 2 spectrum stream
  char buf[400];
  int len;
  uint32_t t0, lastSeq, lastOk;
  uint8_t tx[FRAME];
  int txLen, txOff;
};
static Http hs[6];
static WiFiServer web(80);

static void sendJson(WiFiClient &c) {
  String j = "{\"freq\":" + String(freq) + ",\"rate\":" + String(rate) + ",\"gain\":" + String(gainTenth) + ",\"gains\":[";
  for (int i = 0; i < ngains; i++) j += (i ? "," : "") + String(gains[i]);
  j += "],\"usb\":" + String(usbRate) + ",\"drop\":" + String(dropped) + ",\"clients\":" + String(rtlClients()) +
       ",\"lrpt\":{\"on\":" + String(lrpt.enabled ? 1 : 0) + ",\"lock\":" + String(lrpt.locked ? 1 : 0) + ",\"carrier\":" + String(lrpt.carrierHz, 0) +
       ",\"conf\":" + String(lrpt.acqConf, 1) + ",\"ok\":" + String(lrpt.framesOk) + ",\"bad\":" + String(lrpt.framesBad) + ",\"rs\":" + String(lrpt.rsFixed) +
       ",\"mpdu\":" + String(lrpt.mpdus) + ",\"over\":" + String(lrpt.overruns) + ",\"sdrop\":" + String(lrpt.softDropped) +
       ",\"img\":" + String(lrpt.imgBytes) + ",\"gen\":" + String(lrpt.imgGen) + ",\"pk\":" + String(lrpt.imgPackets) + ",\"full\":" + String(lrpt.imgFull ? 1 : 0) +
       ",\"stk\":" + String(lrpt.stackFree) + ",\"okr\":" + String(lrpt.okRecent) + ",\"badr\":" + String(lrpt.badRecent) + ",\"cpu1\":" + String(lrpt.demodLoad) + ",\"cpu2\":" + String(lrpt.decodeLoad) + "}" +
       ",\"sched\":" + sched_json() + ",\"rssi\":" + String(WiFi.RSSI()) + ",\"snr\":" + String(centreSnr, 1) + ",\"sdr\":" + String(sdrReady() ? 1 : 0) + ",\"up\":" + String(millis() / 1000) + "}";
  c.printf("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", j.length());
  c.print(j);
}

static bool arg(const char *path, const char *key, char *out, int max) {
  const char *q = strchr(path, '?');
  while (q) {
    q++;
    size_t kl = strlen(key);
    if (!strncmp(q, key, kl) && q[kl] == '=') {
      q += kl + 1;
      int n = 0;
      while (*q && *q != '&' && *q != ' ' && n < max - 1) out[n++] = *q++;
      out[n] = 0;
      return true;
    }
    q = strchr(q, '&');
  }
  return false;
}

static void handle(Http &h) {
  char *path = h.buf + 4;
  char *sp = strchr(path, ' ');
  if (strncmp(h.buf, "GET ", 4) || !sp) { h.c.stop(); h.mode = 0; return; }
  *sp = 0;
  if (!strcmp(path, "/stream")) {
    h.c.print("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
    h.c.setNoDelay(true);
    h.mode = 2; h.txLen = h.txOff = 0; h.lastSeq = seq; h.lastOk = millis();
    return;
  }
  if (!strcmp(path, "/") || !strncmp(path, "/?", 2)) {
    h.c.printf("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-cache\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", (unsigned)strlen(PAGE));
    h.c.write((const uint8_t *)PAGE, strlen(PAGE));
  } else if (!strcmp(path, "/wifi") || !strncmp(path, "/savewifi", 9)) {
    if (strncmp(path, "/savewifi", 9) || !wifisetup_save(path, h.c)) wifisetup_page(h.c);
  } else if (!strncmp(path, "/passes", 7)) {
    String j = passes_json();
    h.c.printf("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nCache-Control: no-store\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", j.length());
    h.c.print(j);
  } else if (!strncmp(path, "/passdel", 8)) {
    char v[16];
    bool ok = arg(path, "id", v, sizeof v) && pass_delete(strtoul(v, nullptr, 10));
    h.c.printf("HTTP/1.1 %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", ok ? "200 OK" : "404 Not Found");
  } else if (!strncmp(path, "/pass.bin", 9)) {
    // saved pass: packet log from byte offset "from" (after the file header), at most 256 KB per request
    char v[16];
    uint32_t id = arg(path, "id", v, sizeof v) ? strtoul(v, nullptr, 10) : 0;
    uint32_t from = arg(path, "from", v, sizeof v) ? strtoul(v, nullptr, 10) : 0;
    File f = FFat.open(pass_path(id), "r");
    uint32_t len = f && f.size() > PASS_HEADER ? f.size() - PASS_HEADER : 0;
    if (from > len) from = len;
    uint32_t n = min(len - from, (uint32_t)262144);
    h.c.printf("HTTP/1.1 %s\r\nContent-Type: application/octet-stream\r\nCache-Control: no-store\r\nX-Total: %u\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", f ? "200 OK" : "404 Not Found", (unsigned)len, (unsigned)n);
    if (f) {
      f.seek(PASS_HEADER + from);
      static uint8_t buf[4096];
      for (uint32_t o = 0; o < n && h.c.connected();) { int r = f.read(buf, min(n - o, (uint32_t)sizeof buf)); if (r <= 0 || !h.c.write(buf, r)) break; o += r; }
      f.close();
    }
  } else if (!strncmp(path, "/lrpt.bin", 9)) {
    // image packet log from byte offset "from", at most 256 KB per request
    char v[16];
    uint32_t len, gen, from = arg(path, "from", v, sizeof v) ? strtoul(v, nullptr, 10) : 0;
    const uint8_t *img = lrpt_image(&len, &gen);
    if (from > len) from = len;
    uint32_t n = min(len - from, (uint32_t)262144);
    h.c.printf("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nCache-Control: no-store\r\nX-Total: %u\r\nX-Gen: %u\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", (unsigned)len, (unsigned)gen, (unsigned)n);
    for (uint32_t o = 0; o < n && h.c.connected();) { size_t w = h.c.write(img + from + o, min(n - o, (uint32_t)8192)); if (!w) break; o += w; }
  } else if (!strncmp(path, "/set", 4) || !strncmp(path, "/state", 6)) {
    char v[16];
    if (sdrReady() && !strncmp(path, "/set", 4)) {
      if (arg(path, "f", v, sizeof v)) sdrSetFreq(strtoul(v, nullptr, 10));
      if (arg(path, "g", v, sizeof v)) sdrSetGain(v[0] == 'a' ? -1 : atoi(v));
      if (arg(path, "p", v, sizeof v)) sdrSetDrift(atoi(v));
      if (arg(path, "lrpt", v, sizeof v)) { bool on = v[0] == '1'; if (on != lrpt.enabled) { lrpt_enable(on); sched_decoder_changed(on, true); } }
      for (const char *k : {"auto", "lat", "lon", "minel", "mf", "fakepass"}) if (arg(path, k, v, sizeof v)) sched_set(k, v);
      if (arg(path, "r", v, sizeof v)) { uint32_t r = strtoul(v, nullptr, 10); if (r >= 225001 && r <= 300000 && r != rate) sdrSetRate(r); }
    }
    sendJson(h.c);
  } else {
    h.c.print("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
  }
  h.c.stop();
  h.mode = 0;
}

void web_begin() {
  for (int i = 0; i < NFFT / 2; i++) { cs[i] = cosf(2 * PI * i / NFFT); sn[i] = sinf(2 * PI * i / NFFT); }
  for (int i = 0; i < NFFT; i++) {
    win[i] = 0.5f - 0.5f * cosf(2 * PI * i / NFFT);
    int r = 0;
    for (int b = 0; b < 10; b++) if (i & (1 << b)) r |= 1 << (9 - b);
    rev[i] = r;
  }
  web.begin();
  xTaskCreatePinnedToCore(specTask, "spectrum", 4096, nullptr, 2, nullptr, 1);
}

void web_loop() {
  WiFiClient nc = web.accept();
  if (nc) {
    Http *slot = nullptr;
    for (auto &h : hs) if (!h.mode) { slot = &h; break; }
    if (!slot) nc.stop();
    else { slot->c = nc; slot->mode = 1; slot->len = 0; slot->t0 = millis(); }
  }
  int sc = 0;
  for (auto &h : hs) sc += h.mode == 2;
  streamClients = sc;
  for (auto &h : hs) {
    if (h.mode == 1) {
      while (h.c.available() && h.len < (int)sizeof(h.buf) - 1) h.buf[h.len++] = h.c.read();
      h.buf[h.len] = 0;
      if (strstr(h.buf, "\r\n\r\n") || h.len >= (int)sizeof(h.buf) - 1) handle(h);
      else if (!h.c.connected() || millis() - h.t0 > 4000) { h.c.stop(); h.mode = 0; }
    } else if (h.mode == 2) {
      if (!h.c.connected() || millis() - h.lastOk > 10000) { h.c.stop(); h.mode = 0; continue; }
      if (h.txOff >= h.txLen && seq != h.lastSeq) {
        h.lastSeq = seq;
        memcpy(h.tx, frames[cur], FRAME);
        h.txLen = FRAME; h.txOff = 0;
      }
      if (h.txOff < h.txLen) {
        int w = send(h.c.fd(), h.tx + h.txOff, h.txLen - h.txOff, MSG_DONTWAIT);
        if (w > 0) { h.txOff += w; h.lastOk = millis(); }
      }
    }
  }
}
