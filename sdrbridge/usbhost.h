#pragma once
#include <stdint.h>
typedef void (*stream_cb_t)(const uint8_t *data, int len);
extern volatile uint32_t usbXferErrors;
bool usbhost_begin();
bool usbhost_wait_device(uint32_t timeoutMs);
bool usbhost_gone();
bool usbhost_stream_start(stream_cb_t cb);
void usbhost_stream_stop();
