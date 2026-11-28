// Pass scheduler and pass storage: clock from NTP, orbit elements from Celestrak, passes computed
// on the board; with auto-record on, the Meteor decoder is started and stopped by itself and each
// pass is written to the flash file system.
#pragma once
#include <Arduino.h>
void sched_begin();                       // once, after Wi-Fi is up
void sched_loop();                        // from loop(), acts on pass times
String sched_json();                      // "sched" object for /state
void sched_set(const char *key, const char *val);
void sched_decoder_changed(bool on, bool byUser);   // decoder was switched: note start time / queue a save
String passes_json();                     // saved passes
bool pass_delete(uint32_t id);
String pass_path(uint32_t id);
#define PASS_HEADER 40
