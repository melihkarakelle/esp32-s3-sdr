#include <Arduino.h>
#include <WiFi.h>
#include <DNSServer.h>
#include <Preferences.h>
#include "wifisetup.h"

static String htmlEscape(const String &s) {
  String o;
  for (char ch : s) {
    if (ch == '<') o += "&lt;"; else if (ch == '>') o += "&gt;"; else if (ch == '&') o += "&amp;"; else if (ch == '"') o += "&quot;"; else o += ch;
  }
  return o;
}

static String urlDecode(const char *s, int n) {
  String o;
  for (int i = 0; i < n; i++) {
    if (s[i] == '+') o += ' ';
    else if (s[i] == '%' && i + 2 < n) { char h[3] = {s[i + 1], s[i + 2], 0}; o += (char)strtol(h, nullptr, 16); i += 2; }
    else o += s[i];
  }
  return o;
}

static bool queryArg(const char *path, const char *key, String &out) {
  const char *q = strchr(path, '?');
  size_t kl = strlen(key);
  while (q) {
    q++;
    if (!strncmp(q, key, kl) && q[kl] == '=') {
      const char *v = q + kl + 1, *e = v;
      while (*e && *e != '&' && *e != ' ') e++;
      out = urlDecode(v, e - v);
      return true;
    }
    q = strchr(q, '&');
  }
  return false;
}

void wifisetup_page(WiFiClient &c) {
  int n = WiFi.scanNetworks();
  String opts;
  for (int i = 0; i < n && i < 20; i++) {
    String s = htmlEscape(WiFi.SSID(i));
    if (s.length() && opts.indexOf(">" + s + "<") < 0) opts += "<option>" + s + "</option>";
  }
  WiFi.scanDelete();
  String h = F("<!doctype html><html lang=en><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>ESP32-S3 SDR setup</title><style>body{margin:0;background:#0a0e13;color:#dce5ef;font:16px -apple-system,Segoe UI,Roboto,sans-serif}"
    "main{max-width:420px;margin:0 auto;padding:24px 16px}h1{font-size:20px}p{color:#7b8b9d;font-size:14px}"
    "label{display:block;margin:16px 0 6px;color:#7b8b9d;font-size:13px}input{width:100%;box-sizing:border-box;padding:10px;border-radius:8px;"
    "border:1px solid #1e2936;background:#111821;color:#dce5ef;font:inherit}button{margin-top:20px;width:100%;padding:12px;border:0;border-radius:8px;"
    "background:#38c6ff;color:#04131c;font:600 16px inherit}</style></head><body><main><h1>ESP32-S3 SDR &middot; Wi-Fi</h1>"
    "<p>Choose the network the receiver should join. It restarts and is then reachable at <b>http://esp32-sdr.local</b> on that network.</p>"
    "<form action=/savewifi><label for=s>Network (2.4 GHz)</label><input id=s name=s list=nets autocomplete=off required><datalist id=nets>");
  h += opts;
  h += F("</datalist><label for=p>Password</label><input id=p name=p type=password><button>Save and restart</button></form></main></body></html>");
  c.printf("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", h.length());
  c.print(h);
}

bool wifisetup_save(const char *path, WiFiClient &c) {
  String ssid, pass;
  if (!queryArg(path, "s", ssid) || !ssid.length() || ssid.length() > 32 || pass.length() > 64) return false;
  queryArg(path, "p", pass);
  Preferences p;
  p.begin("sdr", false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
  String h = "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'><body style='background:#0a0e13;color:#dce5ef;font:16px sans-serif;padding:24px'>"
             "<h2>Saved</h2><p>The receiver restarts and joins <b>" + htmlEscape(ssid) + "</b>. Reconnect to that network and open <b>http://esp32-sdr.local</b>.</p>";
  c.printf("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", h.length());
  c.print(h);
  c.flush();
  delay(800);
  ESP.restart();
  return true;
}

void wifisetup_run(bool haveStored) {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_AP_STA);   // STA part is needed for the network scan
  WiFi.softAP(SETUP_SSID, SETUP_PASS);
  delay(100);
  DNSServer dns;
  dns.start(53, "*", WiFi.softAPIP());   // every name points here, so phones show the page by themselves
  WiFiServer srv(80);
  srv.begin();
  Serial.printf("WIFI setup mode: join \"%s\" (password %s), open http://%s\n", SETUP_SSID, SETUP_PASS, WiFi.softAPIP().toString().c_str());
  uint32_t t0 = millis();
  String line;
  for (;;) {
    dns.processNextRequest();
    while (Serial.available()) {   // serial "w <ssid>\t<password>" works here too (setwifi.py)
      char ch = Serial.read();
      if (ch != '\n' && ch != '\r') { if (line.length() < 120) line += ch; continue; }
      int tab = line.indexOf('\t');
      if (line.startsWith("w ") && tab > 2) {
        Preferences p; p.begin("sdr", false);
        p.putString("ssid", line.substring(2, tab)); p.putString("pass", line.substring(tab + 1)); p.end();
        Serial.println("WIFI saved, restarting"); delay(200); ESP.restart();
      }
      line = "";
    }
    WiFiClient c = srv.accept();
    if (c) {
      char buf[400]; int len = 0; uint32_t t = millis();
      while (c.connected() && millis() - t < 2000 && len < (int)sizeof buf - 1) {
        while (c.available() && len < (int)sizeof buf - 1) buf[len++] = c.read();
        buf[len] = 0;
        if (strstr(buf, "\r\n\r\n")) break;
        delay(2);
      }
      char *path = buf + 4, *sp = strchr(path, ' ');
      if (!strncmp(buf, "GET ", 4) && sp) {
        *sp = 0;
        if (strncmp(path, "/savewifi", 9) || !wifisetup_save(path, c)) wifisetup_page(c);
      }
      c.stop();
    }
    // a stored network that was down (e.g. router still booting after a power cut): try again after 5 min if nobody set it up
    if (haveStored && WiFi.softAPgetStationNum() == 0 && millis() - t0 > 300000) { Serial.println("WIFI setup timeout, retrying stored network"); ESP.restart(); }
    delay(5);
  }
}
