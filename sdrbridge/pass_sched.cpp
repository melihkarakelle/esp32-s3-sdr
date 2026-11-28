#include <Arduino.h>
#include <WiFi.h>
#include <FFat.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <freertos/idf_additions.h>
#include <time.h>
#include "shared.h"
#include "lrpt_task.h"
#include "pass_sched.h"
extern "C" {
#include "src/orbit/orbit.h"
}

#define NPASS 6
#define SAT_CATNR "59051"   // METEOR-M2 4
// Elements of 2026-11-28, used until a fresh set has been downloaded
static const char *TLE1_DEFAULT = "1 59051U 24039A   26332.29042311 -.00000001  00000+0  19178-4 0  9997";
static const char *TLE2_DEFAULT = "2 59051  98.7264 289.7083 0008025  59.3008 300.8960 14.22444628142599";

struct Header { char magic[4]; uint32_t ver, aos, los; float maxEl; uint32_t framesOk, framesBad, packets, bytes, freq; };
static_assert(sizeof(Header) == PASS_HEADER, "header size");

static Preferences cfg;
static SemaphoreHandle_t lock;
static Orbit orbit;
static Pass passes[NPASS];
static int npass;
static bool timeOk, fsOk, autoRec, recording, recomputeNeeded = true, fake;
static float lat = 0, lon = 0;
static int minEl = 20;
static uint32_t meteorFreq = 137900000, tleFetched, lastTleTry, userStart;
static Pass recPass;
static volatile bool saveQueued, saving;
static Header saveMeta;
static String lastSaveMsg = "";

static uint32_t now() { return (uint32_t)time(nullptr); }
static bool locOk() { return lat != 0 || lon != 0; }

static bool loadTle(const String &l1, const String &l2) {
  Orbit o;
  if (!orbit_from_tle(&o, l1.c_str(), l2.c_str())) return false;
  xSemaphoreTake(lock, portMAX_DELAY); orbit = o; recomputeNeeded = true; xSemaphoreGive(lock);
  return true;
}

static void fetchTle() {
  lastTleTry = millis();
  NetworkClientSecure tls;
  tls.setInsecure();   // public orbit data, nothing secret in either direction
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(tls, "https://celestrak.org/NORAD/elements/gp.php?CATNR=" SAT_CATNR "&FORMAT=TLE")) return;
  int code = http.GET();
  if (code == 200) {
    String body = http.getString();
    int a = body.indexOf("\n1 "), b = body.indexOf("\n2 ");
    if (body.startsWith("1 ")) a = -1;
    if (b > 0) {
      String l1 = body.substring(a + 1, b); l1.trim();
      String l2 = body.substring(b + 1); int e = l2.indexOf('\n'); if (e > 0) l2 = l2.substring(0, e); l2.trim();
      if (loadTle(l1, l2)) {
        cfg.putString("tle1", l1); cfg.putString("tle2", l2);
        tleFetched = now(); cfg.putUInt("tlet", tleFetched);
        Serial.println("sched: orbit elements updated");
      }
    }
  } else {
    char err[100] = "";
    tls.lastError(err, sizeof err);
    Serial.printf("sched: element download failed (%d) %s, heap %u, largest block %u\n", code, err, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  }
  http.end();
}

static void computePasses() {
  Pass list[NPASS]; int n = 0;
  Orbit o; float la, lo; int me;
  xSemaphoreTake(lock, portMAX_DELAY); o = orbit; la = lat; lo = lon; me = minEl; recomputeNeeded = false; xSemaphoreGive(lock);
  double from = now();
  while (n < NPASS && orbit_next_pass(&o, from, 3 * 86400.0, la, lo, me, &list[n])) { from = list[n].los + 60; n++; vTaskDelay(1); }
  xSemaphoreTake(lock, portMAX_DELAY);
  if (!recomputeNeeded && !fake) { memcpy(passes, list, sizeof list); npass = n; }
  xSemaphoreGive(lock);
  Serial.printf("sched: %d passes computed\n", n);
}

String pass_path(uint32_t id) { return "/p" + String(id) + ".bin"; }

static void savePass() {
  uint32_t len, gen;
  const uint8_t *img = lrpt_image(&len, &gen);
  saving = true;
  if (!fsOk || !img || !len) { lastSaveMsg = "nothing saved"; saving = false; return; }
  // make room: delete the oldest passes until this one fits
  while (FFat.totalBytes() - FFat.usedBytes() < len + PASS_HEADER + 65536) {
    File root = FFat.open("/"); uint32_t oldest = 0xFFFFFFFF;
    for (File f = root.openNextFile(); f; f = root.openNextFile()) { String nm = f.name(); if (nm.startsWith("p")) { uint32_t id = strtoul(nm.c_str() + 1, nullptr, 10); if (id < oldest) oldest = id; } }
    if (oldest == 0xFFFFFFFF || !FFat.remove(pass_path(oldest))) break;
    Serial.printf("sched: removed old pass %u\n", (unsigned)oldest);
  }
  Header h = saveMeta; memcpy(h.magic, "MPAS", 4); h.ver = 1; h.bytes = len;
  File f = FFat.open(pass_path(h.aos), "w");
  bool ok = f && f.write((const uint8_t *)&h, sizeof h) == sizeof h;
  for (uint32_t o = 0; ok && o < len; o += 4096) { uint32_t n = min(len - o, (uint32_t)4096); ok = f.write(img + o, n) == n; vTaskDelay(1); }
  if (f) f.close();
  if (!ok) FFat.remove(pass_path(h.aos));
  lastSaveMsg = ok ? "saved " + String(len / 1024) + " kB" : "save failed";
  Serial.printf("sched: pass %u %s\n", (unsigned)h.aos, lastSaveMsg.c_str());
  saving = false;
}

static void schedTask(void *) {
  fsOk = FFat.begin(true);   // formats the partition the first time (takes a while)
  Serial.printf("sched: storage %s, %u kB free\n", fsOk ? "ok" : "FAILED", fsOk ? (unsigned)((FFat.totalBytes() - FFat.usedBytes()) / 1024) : 0);
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (saveQueued) { saveQueued = false; savePass(); }
    if (!timeOk && now() > 1700000000) { timeOk = true; recomputeNeeded = true; Serial.println("sched: clock set"); }
    bool idle = !lrpt.enabled && !saving;
    if (idle && WiFi.status() == WL_CONNECTED && timeOk && (!tleFetched || now() - tleFetched > 86400) && (!lastTleTry || millis() - lastTleTry > 600000)) fetchTle();
    if (timeOk && locOk() && orbit.valid) {
      xSemaphoreTake(lock, portMAX_DELAY);
      bool expired = npass == 0 || passes[0].los + 30 < now();
      if (expired && fake) fake = false;
      bool need = recomputeNeeded || (expired && !recording);
      xSemaphoreGive(lock);
      if (need && idle) computePasses();
    }
  }
}

void sched_begin() {
  lock = xSemaphoreCreateMutex();
  cfg.begin("sched", false);
  lat = cfg.getFloat("lat", 0); lon = cfg.getFloat("lon", 0);
  autoRec = cfg.getBool("auto", false);
  minEl = cfg.getInt("minel", 20);
  meteorFreq = cfg.getUInt("mfreq", 137900000);
  tleFetched = cfg.getUInt("tlet", 0);
  if (!loadTle(cfg.getString("tle1", TLE1_DEFAULT), cfg.getString("tle2", TLE2_DEFAULT))) loadTle(TLE1_DEFAULT, TLE2_DEFAULT);
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  // internal-RAM stack: this task writes to flash, and flash access is not allowed from a PSRAM stack
  xTaskCreatePinnedToCore(schedTask, "sched", 10240, nullptr, 1, nullptr, 0);
}

void sched_decoder_changed(bool on, bool byUser) {
  if (on) { if (byUser) userStart = now(); return; }
  if (lrpt.imgPackets < 28) return;   // less than one image line: not worth a file
  memset(&saveMeta, 0, sizeof saveMeta);
  if (recording) { saveMeta.aos = recPass.aos; saveMeta.los = recPass.los; saveMeta.maxEl = recPass.max_el; }
  else { saveMeta.aos = userStart ? userStart : now(); saveMeta.los = now(); }
  saveMeta.framesOk = lrpt.framesOk; saveMeta.framesBad = lrpt.framesBad; saveMeta.packets = lrpt.imgPackets; saveMeta.freq = freq;
  saveQueued = true;
}

void sched_loop() {
  static uint32_t last;
  if (millis() - last < 1000) return;
  last = millis();
  if (!timeOk || !sdrReady()) return;
  uint32_t t = now();
  if (recording) {
    if (t >= recPass.los + 15) { lrpt_enable(false); sched_decoder_changed(false, false); recording = false; Serial.println("sched: pass over"); }
    return;
  }
  if (!autoRec || saving || saveQueued || lrpt.enabled) return;
  xSemaphoreTake(lock, portMAX_DELAY);
  Pass p = passes[0]; int n = npass;
  xSemaphoreGive(lock);
  if (n && t + 30 >= p.aos && t < p.los) {
    recPass = p; recording = true;
    if (rate != 250000) sdrSetRate(250000);
    sdrSetFreq(meteorFreq); sdrSetGain(-1);
    lrpt_enable(true);
    Serial.println("sched: pass starting, decoder on");
  }
}

void sched_set(const char *key, const char *val) {
  xSemaphoreTake(lock, portMAX_DELAY);
  if (!strcmp(key, "auto")) { autoRec = val[0] == '1'; cfg.putBool("auto", autoRec); }
  else if (!strcmp(key, "lat")) { lat = atof(val); cfg.putFloat("lat", lat); recomputeNeeded = true; }
  else if (!strcmp(key, "lon")) { lon = atof(val); cfg.putFloat("lon", lon); recomputeNeeded = true; }
  else if (!strcmp(key, "minel")) { minEl = constrain(atoi(val), 0, 80); cfg.putInt("minel", minEl); recomputeNeeded = true; }
  else if (!strcmp(key, "mf")) { meteorFreq = strtoul(val, nullptr, 10); cfg.putUInt("mfreq", meteorFreq); }
  else if (!strcmp(key, "fakepass") && timeOk) {   // test aid: a pretend pass starting in <val> seconds, 30 s long
    memmove(passes + 1, passes, sizeof(Pass) * (NPASS - 1));
    passes[0].aos = now() + atoi(val); passes[0].tca = passes[0].aos + 15; passes[0].los = passes[0].aos + 30;
    passes[0].max_el = 45; passes[0].az_aos = 180; passes[0].az_los = 0;
    if (npass < NPASS) npass++;
    fake = true;
  }
  xSemaphoreGive(lock);
}

String sched_json() {
  xSemaphoreTake(lock, portMAX_DELAY);
  String j = "{\"time\":" + String(timeOk ? now() : 0) + ",\"auto\":" + String(autoRec ? 1 : 0) + ",\"rec\":" + String(recording ? 1 : 0) +
             ",\"saving\":" + String(saving || saveQueued ? 1 : 0) + ",\"lat\":" + String(lat, 3) + ",\"lon\":" + String(lon, 3) + ",\"minel\":" + String(minEl) +
             ",\"mf\":" + String(meteorFreq) + ",\"tle\":" + String((uint32_t)orbit.epoch) + ",\"tlefetched\":" + String(tleFetched) +
             ",\"fs\":" + String(fsOk ? (uint32_t)((FFat.totalBytes() - FFat.usedBytes()) / 1024) : 0) + ",\"msg\":\"" + lastSaveMsg + "\",\"next\":[";
  for (int i = 0; i < npass; i++)
    j += String(i ? "," : "") + "[" + String(passes[i].aos) + "," + String(passes[i].los) + "," + String(passes[i].max_el, 0) + "," + String(passes[i].az_aos, 0) + "," + String(passes[i].az_los, 0) + "]";
  xSemaphoreGive(lock);
  return j + "]}";
}

String passes_json() {
  String j = "[";
  if (fsOk && !saving) {
    File root = FFat.open("/");
    for (File f = root.openNextFile(); f; f = root.openNextFile()) {
      Header h;
      if (f.read((uint8_t *)&h, sizeof h) != sizeof h || memcmp(h.magic, "MPAS", 4)) continue;
      j += String(j.length() > 1 ? "," : "") + "{\"id\":" + String(h.aos) + ",\"los\":" + String(h.los) + ",\"el\":" + String(h.maxEl, 0) + ",\"ok\":" + String(h.framesOk) +
           ",\"bad\":" + String(h.framesBad) + ",\"pk\":" + String(h.packets) + ",\"bytes\":" + String(h.bytes) + ",\"freq\":" + String(h.freq) + "}";
    }
  }
  return j + "]";
}

bool pass_delete(uint32_t id) { return fsOk && !saving && FFat.remove(pass_path(id)); }
