// Meteor-M2 LRPT decoding on the board: IQ ring -> OQPSK demod -> Viterbi/RS frame decode.
#pragma once
#include <stdint.h>
struct LrptStats {
  bool enabled, locked;
  float carrierHz, acqHz, acqConf;
  uint32_t framesOk, framesBad, rsFixed, mpdus, overruns, softDropped;
  uint8_t demodLoad, decodeLoad;  // percent of one CPU core
  uint16_t okRecent, badRecent;   // frames in the last second
  uint32_t imgPackets, imgBytes, imgGen;
  bool imgFull;
  uint32_t stackFree;  // smallest free stack of the two decoder tasks, bytes
};
extern LrptStats lrpt;
void lrpt_enable(bool on);
// Image packet log of the current pass (kept in PSRAM until the decoder is started again)
const uint8_t *lrpt_image(uint32_t *len, uint32_t *generation);
void lrpt_tick();  // call about once a second from loop()
