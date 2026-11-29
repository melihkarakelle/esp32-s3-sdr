// Wi-Fi setup without a computer: when no network is stored (or it cannot be joined) the board opens
// its own access point "ESP32-S3-SDR-Setup" with a setup page. The same page is at /wifi later.
#pragma once
#include <WiFi.h>
#define SETUP_SSID "ESP32-S3-SDR-Setup"
#define SETUP_PASS "esp32sdr"
void wifisetup_run(bool haveStored);           // blocks in setup mode until the board restarts
void wifisetup_page(WiFiClient &c);            // HTML form (scans for networks)
bool wifisetup_save(const char *path, WiFiClient &c);   // handles /savewifi?s=..&p=..; restarts on success
