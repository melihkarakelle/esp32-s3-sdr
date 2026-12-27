// State shared between the bridge sketch and the web UI server.
#pragma once
#include <stdint.h>
extern uint8_t *ring;
extern const uint32_t RING;
extern volatile uint32_t wtotal, dropped;
extern uint32_t rate, freq, usbRate;
extern int gainTenth;  // tuner gain in 0.1 dB, -1 = automatic
extern int ngains, gains[40];
extern volatile float centreSnr;  // dB above the noise floor at the centre frequency (+-10 kHz)
bool sdrReady();
int rtlClients();
void sdrSetFreq(uint32_t hz);
void sdrSetGain(int tenth);
void sdrSetRate(uint32_t hz);
void sdrSetDrift(int ppm);
void web_begin();
void web_loop();
