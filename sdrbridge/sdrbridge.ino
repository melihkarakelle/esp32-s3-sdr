// ESP32-S3 + RTL-SDR on the USB-OTG port, served over Wi-Fi with the rtl_tcp protocol (port 1234).
// Any rtl_tcp client (SatDump, SDR++, GQRX) can connect to esp32-sdr.local:1234.
// USB full-speed limits lossless sample rates to <= 300 ksps (250000 is the tested default).
// Serial (921600): "w <ssid>\t<pass>" stores Wi-Fi settings, "i" prints status.
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <lwip/sockets.h>
#include "usbhost.h"
#include "shared.h"
#include "lrpt_task.h"
#include "pass_sched.h"
#include "wifisetup.h"
#include "src/rtl/rtl-sdr.h"

static rtlsdr_dev_t *sdr;
static Preferences prefs;
static WiFiServer server(1234);
// Test input: a client on port 1235 sends u8 IQ that replaces the dongle samples (for decoder tests).
static WiFiServer injectServer(1235);
static WiFiClient injectClient;
static volatile bool injecting;
// Up to 3 clients get the same stream (SatDump may open a second connection; a stale one must not block).
struct Peer { WiFiClient c; uint32_t rd; uint8_t cmd[5]; int cl; bool on; uint32_t lastOk; };
static Peer peers[3];

// single-producer (USB task) / single-consumer (loop) ring buffer in PSRAM
const uint32_t RING = 1 << 20;
uint8_t *ring;
volatile uint32_t wtotal;  // bytes ever written to the ring (wraps, differences stay valid)
volatile uint32_t dropped;
static volatile uint32_t rxBytes, sentBytes;
uint32_t rate = 250000, freq = 137900000, usbRate;
int gainTenth = -1;
int ngains, gains[40];
int ppmDrift=0;

static void onData(const uint8_t *d, int len) {
  rxBytes += len;
  if (injecting) return;
  uint32_t w = wtotal & (RING - 1);
  uint32_t first = min((uint32_t)len, RING - w);
  memcpy(ring + w, d, first);
  if (first < (uint32_t)len) memcpy(ring, d + first, len - first);
  wtotal += len;
}

static void restartStream() {
  usbhost_stream_stop();
  rtlsdr_reset_buffer(sdr);
  usbhost_stream_start(onData);
}

bool sdrReady() { return sdr != nullptr; }
void sdrSetFreq(uint32_t hz) {
  if (hz < 24000000) hz = 24000000;
  if (hz > 1766000000) hz = 1766000000;
  freq = hz;
  rtlsdr_set_center_freq(sdr, hz);
}
void sdrSetGain(int tenth) {
  gainTenth = tenth;
  if (tenth < 0) rtlsdr_set_tuner_gain_mode(sdr, 0);
  else { rtlsdr_set_tuner_gain_mode(sdr, 1); rtlsdr_set_tuner_gain(sdr, tenth); }
}
void sdrSetRate(uint32_t hz) {
  rate = hz;
  usbhost_stream_stop();
  rtlsdr_set_sample_rate(sdr, hz);
  restartStream();
  if (hz > 300000) Serial.printf("WARN rate %u too high for full-speed USB, samples will drop\n", (unsigned)hz);
}

void sdrSetDrift(int ppm) {
  ppmDrift = ppm;
  usbhost_stream_stop();
  rtlsdr_set_freq_correction(sdr,ppmDrift);
  restartStream();
}

// rtl_tcp client commands
static void applyCmd(uint8_t c, uint32_t v) {
  switch (c) {
    case 0x01: sdrSetFreq(v); break;
    case 0x02: sdrSetRate(v); break;
    case 0x03: if (!v) sdrSetGain(-1); else if (gainTenth < 0) sdrSetGain(gains[ngains / 2]); break;
    case 0x04: sdrSetGain(v); break;
    case 0x05: rtlsdr_set_freq_correction(sdr, (int)v); break;
    case 0x08: rtlsdr_set_agc_mode(sdr, v); break;
    case 0x0d: if ((int)v < ngains) sdrSetGain(gains[v]); break;
    case 0x0e: rtlsdr_set_bias_tee(sdr, v); break;
    default: break;  // IF gain, test mode, direct sampling, offset tuning, xtal: ignored
  }
  Serial.printf("cmd %02x %u\n", c, (unsigned)v);
}
int rtlClients() { return peers[0].on + peers[1].on + peers[2].on; }

static bool wifiConnect() {
  String ssid = prefs.getString("ssid", ""), pass = prefs.getString("pass", "");
  if (!ssid.length()) { Serial.println("WIFI no settings stored"); return false; }
  WiFi.setHostname("esp32-sdr");
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.begin(ssid.c_str(), pass.c_str());
  for (int i = 0; i < 80 && WiFi.status() != WL_CONNECTED; i++) delay(250);
  if (WiFi.status() != WL_CONNECTED) { Serial.println("WIFI connect failed"); return false; }
  Serial.printf("WIFI ok ip %s rssi %d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  MDNS.begin("esp32-sdr");
  MDNS.addService("rtl_tcp", "tcp", 1234);
  MDNS.addService("http", "tcp", 80);
  web_begin();
  sched_begin();
  server.begin();
  injectServer.begin();
  server.setNoDelay(true);
  return true;
}

void setup() {
  Serial.begin(921600);
  delay(300);
  Serial.println("\n== sdrbridge ==");
  // power-on LED check: bright red, green, blue
  ledWrite(120, 0, 0); delay(400); ledWrite(0, 120, 0); delay(400); ledWrite(0, 0, 120); delay(400); ledWrite(0, 0, 0);
  prefs.begin("sdr", false);
  ring = (uint8_t *)ps_malloc(RING);
  if (!wifiConnect()) wifisetup_run(prefs.getString("ssid", "").length() > 0);   // no network: setup access point
  if (!usbhost_begin()) { Serial.println("usb host init failed"); return; }
  while (!usbhost_wait_device(5000)) Serial.println("...no dongle");
  if (rtlsdr_open(&sdr, 0)) { Serial.println("rtlsdr_open failed"); sdr = nullptr; return; }
  ngains = rtlsdr_get_tuner_gains(sdr, gains);
  rtlsdr_set_sample_rate(sdr, rate);
  rtlsdr_set_center_freq(sdr, freq);
  rtlsdr_set_tuner_gain_mode(sdr, 0);
  rtlsdr_reset_buffer(sdr);
  usbhost_stream_start(onData);
  Serial.printf("SDR ok tuner %d\n", (int)rtlsdr_get_tuner_type(sdr));
}

// On-board RGB LED (WS2812 on GPIO48; some ESP32-S3 boards use GPIO38, so both are driven).
static void ledWrite(uint8_t r, uint8_t g, uint8_t b) {
  static uint32_t last = 0xFFFFFFFF;
  uint32_t v = (r << 16) | (g << 8) | b;
  if (v == last) return;  // only talk to the LED when the colour changes
  last = v;
  rgbLedWrite(48, r, g, b);
  rgbLedWrite(38, r, g, b);
}
static void ledUpdate() {
  if (lrpt.enabled) {
    // Meteor mode: status, not level. blue = waiting, yellow = frames arriving but some fail, green = clean frames
    // Only frames that pass the Reed-Solomon check count: noise and interference cannot fake them
    if (lrpt.okRecent && !lrpt.badRecent) ledWrite(0, 40, 0);
    else if (lrpt.okRecent) ledWrite(40, 28, 0);
    else ledWrite(0, 0, 10);
    return;
  }
  // SDR mode: green, brighter with the signal at the centre frequency (4 dB = floor ripple, 30 dB = full)
  static float lvl = 0;
  lvl += (centreSnr - lvl) * 0.35f;
  float t = (lvl - 4.f) / 26.f;
  t = t < 0 ? 0 : t > 1 ? 1 : t;
  ledWrite(0, (uint8_t)(2.f + 100.f * t * t), 0);  // squared: the eye sees brightness roughly logarithmically
}

static void serialLine(char *l) {
  if (l[0] == 'w' && l[1] == ' ') {
    char *tab = strchr(l + 2, '\t');
    if (!tab) return;
    *tab = 0;
    prefs.putString("ssid", l + 2);
    prefs.putString("pass", tab + 1);
    Serial.println("WIFI saved, restarting");
    delay(200);
    ESP.restart();
  }
}

void loop() {
  static char line[160];
  static int ll = 0;
  static uint32_t last = 0;
  while (Serial.available()) {
    char ch = Serial.read();
    if (ch == '\n' || ch == '\r') { line[ll] = 0; if (ll) serialLine(line); ll = 0; }
    else if (ll < 158) line[ll++] = ch;
  }
  if (sdr && WiFi.status() == WL_CONNECTED) {
    WiFiClient nc = server.accept();
    if (nc) {
      Peer *slot = nullptr;
      for (auto &p : peers) if (!p.on) { slot = &p; break; }
      if (!slot) { slot = &peers[0]; slot->c.stop(); Serial.println("slots full, replaced oldest"); }
      slot->c = nc;
      slot->c.setNoDelay(true);
      uint8_t hdr[12] = {'R', 'T', 'L', '0', 0, 0, 0, (uint8_t)rtlsdr_get_tuner_type(sdr), 0, 0, 0, (uint8_t)ngains};
      slot->c.write(hdr, 12);
      slot->cl = 0; slot->rd = wtotal; slot->on = true; slot->lastOk = millis();
      Serial.printf("client %s\n", slot->c.remoteIP().toString().c_str());
    }
    for (auto &p : peers) {
      if (!p.on) continue;
      if (!p.c.connected() || millis() - p.lastOk > 15000) { p.c.stop(); p.on = false; Serial.println("client gone"); continue; }
      while (p.c.available()) {
        p.cmd[p.cl++] = p.c.read();
        if (p.cl == 5) { p.cl = 0; applyCmd(p.cmd[0], ((uint32_t)p.cmd[1] << 24) | (p.cmd[2] << 16) | (p.cmd[3] << 8) | p.cmd[4]); }
      }
      uint32_t lag = wtotal - p.rd;
      if (lag > RING - 65536) { dropped += lag; p.rd = wtotal; lag = 0; }  // client too slow: skip ahead
      int rounds = 0;
      while (lag >= 1024 && rounds++ < 8) {
        uint32_t r = p.rd & (RING - 1);
        uint32_t n = min(min(lag, RING - r), (uint32_t)8192);
        int w = send(p.c.fd(), ring + r, n, MSG_DONTWAIT);  // never block: a stalled client must not starve the others
        if (w <= 0) break;
        sentBytes += w; p.rd += w; p.lastOk = millis();
        lag = wtotal - p.rd;
      }
    }
  }
  if (WiFi.status() == WL_CONNECTED) web_loop();
  if (WiFi.status() == WL_CONNECTED) {
    if (!injectClient || !injectClient.connected()) {
      if (injecting) { injecting = false; Serial.println("inject end"); }
      WiFiClient c = injectServer.accept();
      if (c) { injectClient = c; injecting = true; Serial.println("inject start"); }
    } else {
      // keep at most ~100 ms of injected samples ahead; the sender paces itself to the sample rate
      for (int rounds = 0; rounds < 8 && injectClient.available() >= 2; rounds++) {
        uint32_t w = wtotal & (RING - 1);
        int n = injectClient.read(ring + w, min((uint32_t)8192, RING - w) & ~1u);
        if (n <= 0) break;
        if (n & 1) { ring[w + n] = 127; n++; }
        wtotal += n;
      }
    }
  }
  lrpt_tick();
  sched_loop();
  static uint32_t lastLed = 0;
  if (millis() - lastLed >= 60) { lastLed = millis(); if (sdr) ledUpdate(); else ledWrite(8, 0, 8); }
  if (millis() - last >= 2000) {
    uint32_t dt = millis() - last; last = millis();
    uint32_t b = rxBytes; rxBytes = 0;
    usbRate = (uint64_t)b * 1000 / dt;
    uint32_t s = sentBytes; sentBytes = 0;
    Serial.printf("STAT usb %u B/s net %u B/s drop %u clients %d err %u%s wifi %d\n", (unsigned)((uint64_t)b * 1000 / dt),
                  (unsigned)((uint64_t)s * 1000 / dt), (unsigned)dropped, rtlClients(),
                  (unsigned)usbXferErrors, usbhost_gone() ? " GONE" : "", WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0);
    if (usbhost_gone()) { Serial.println("dongle lost, restarting"); delay(500); ESP.restart(); }
  }
  delay(1);
}
