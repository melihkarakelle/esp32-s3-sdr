// ESP32-S3 USB host layer: opens the RTL2832U dongle, gives librtlsdr its control transfers,
// and streams the bulk IN endpoint.
#include <Arduino.h>
#include "usbhost.h"
extern "C" {
#include "usb/usb_host.h"
#include "src/rtl/esp_libusb.h"
}

static usb_host_client_handle_t client;
static usb_device_handle_t dev;
static usb_transfer_t *ctrl;
static SemaphoreHandle_t ctrlDone, ctrlMutex;
static volatile uint8_t newAddr;
static volatile bool devGone;
static char sManu[64], sProd[64], sSer[64];

#define CTRL_BUF 1024
#define N_XFER 4
#define XFER_LEN 4096
static usb_transfer_t *bulk[N_XFER];
static volatile bool streaming;
static stream_cb_t streamCb;
volatile uint32_t usbXferErrors;

static void clientCb(const usb_host_client_event_msg_t *msg, void *) {
  if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) newAddr = msg->new_dev.address;
  else devGone = true;
}
static void libTask(void *) {
  for (;;) { uint32_t f; usb_host_lib_handle_events(portMAX_DELAY, &f); }
}
static void clientTask(void *) {
  for (;;) usb_host_client_handle_events(client, portMAX_DELAY);
}
static void ctrlCb(usb_transfer_t *) { xSemaphoreGive(ctrlDone); }

static void copyStr(const usb_str_desc_t *s, char *out, int max) {
  out[0] = 0;
  if (!s) return;
  int n = (s->bLength - 2) / 2;
  if (n > max - 1) n = max - 1;
  for (int i = 0; i < n; i++) out[i] = (char)s->wData[i];
  out[n] = 0;
}

bool usbhost_begin() {
  usb_host_config_t cfg = {};
  cfg.intr_flags = ESP_INTR_FLAG_LEVEL1;
  if (usb_host_install(&cfg) != ESP_OK) return false;
  xTaskCreatePinnedToCore(libTask, "usblib", 4096, nullptr, 20, nullptr, 0);
  usb_host_client_config_t cc = {};
  cc.max_num_event_msg = 8;
  cc.async.client_event_callback = clientCb;
  if (usb_host_client_register(&cc, &client) != ESP_OK) return false;
  ctrlDone = xSemaphoreCreateBinary();
  ctrlMutex = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(clientTask, "usbclient", 6144, nullptr, 19, nullptr, 0);
  return true;
}

bool usbhost_gone() { return devGone; }

// Waits for the dongle, opens it and claims interface 0.
bool usbhost_wait_device(uint32_t timeoutMs) {
  uint32_t t0 = millis();
  while (!newAddr) { if (millis() - t0 > timeoutMs) return false; delay(20); }
  uint8_t a = newAddr; newAddr = 0;
  if (usb_host_device_open(client, a, &dev) != ESP_OK) return false;
  usb_device_info_t info;
  usb_host_device_info(dev, &info);
  copyStr(info.str_desc_manufacturer, sManu, sizeof sManu);
  copyStr(info.str_desc_product, sProd, sizeof sProd);
  copyStr(info.str_desc_serial_num, sSer, sizeof sSer);
  const usb_device_desc_t *dd;
  usb_host_get_device_descriptor(dev, &dd);
  Serial.printf("USB device %04x:%04x %s %s\n", dd->idVendor, dd->idProduct, sManu, sProd);
  if (usb_host_interface_claim(client, dev, 0, 0) != ESP_OK) { Serial.println("claim failed"); return false; }
  if (usb_host_transfer_alloc(8 + CTRL_BUF, 0, &ctrl) != ESP_OK) return false;
  for (int i = 0; i < N_XFER; i++)
    if (usb_host_transfer_alloc(XFER_LEN, 0, &bulk[i]) != ESP_OK) return false;
  return true;
}

extern "C" struct libusb_device_handle *esp_usb_devh(void) { return (struct libusb_device_handle *)dev; }
extern "C" int esp_usb_strings(char *m, char *p, char *s) {
  if (m) strcpy(m, sManu);
  if (p) strcpy(p, sProd);
  if (s) strcpy(s, sSer);
  return 0;
}

extern "C" int libusb_control_transfer(struct libusb_device_handle *, uint8_t bmRequestType, uint8_t bRequest,
                                       uint16_t wValue, uint16_t wIndex, unsigned char *data, uint16_t wLength,
                                       unsigned int timeout) {
  if (!dev || devGone || wLength > CTRL_BUF) return -1;
  xSemaphoreTake(ctrlMutex, portMAX_DELAY);
  bool in = bmRequestType & 0x80;
  usb_setup_packet_t *s = (usb_setup_packet_t *)ctrl->data_buffer;
  s->bmRequestType = bmRequestType;
  s->bRequest = bRequest;
  s->wValue = wValue;
  s->wIndex = wIndex;
  s->wLength = wLength;
  if (!in && wLength) memcpy(ctrl->data_buffer + 8, data, wLength);
  // IN data stage length must be a multiple of the EP0 packet size (64)
  ctrl->num_bytes = 8 + (in ? ((wLength + 63) & ~63) : wLength);
  ctrl->device_handle = dev;
  ctrl->bEndpointAddress = 0;
  ctrl->callback = ctrlCb;
  ctrl->context = nullptr;
  int r = -1;
  xSemaphoreTake(ctrlDone, 0);
  if (usb_host_transfer_submit_control(client, ctrl) == ESP_OK) {
    if (xSemaphoreTake(ctrlDone, pdMS_TO_TICKS(timeout + 1000)) == pdTRUE &&
        ctrl->status == USB_TRANSFER_STATUS_COMPLETED) {
      r = ctrl->actual_num_bytes - 8;
      if (r > wLength) r = wLength;
      if (in && r > 0) memcpy(data, ctrl->data_buffer + 8, r);
    }
  }
  xSemaphoreGive(ctrlMutex);
  return r;
}

extern "C" int libusb_bulk_transfer(struct libusb_device_handle *, unsigned char, unsigned char *, int, int *,
                                    unsigned int) {
  return -1;  // sync reads unused; streaming goes through usbhost_stream_start
}

static void bulkCb(usb_transfer_t *t) {
  if (t->status == USB_TRANSFER_STATUS_COMPLETED) {
    if (streamCb && t->actual_num_bytes) streamCb(t->data_buffer, t->actual_num_bytes);
  } else {
    if (usbXferErrors < 6) if (0) ets_printf("bulk status %d actual %d\n", (int)t->status, (int)t->actual_num_bytes);
    usbXferErrors++;
  }
  if (streaming && !devGone) {
    if (usb_host_transfer_submit(t) != ESP_OK) usbXferErrors++;
  }
}

bool usbhost_stream_start(stream_cb_t cb) {
  streamCb = cb;
  streaming = true;
  for (int i = 0; i < N_XFER; i++) {
    bulk[i]->device_handle = dev;
    bulk[i]->bEndpointAddress = 0x81;
    bulk[i]->num_bytes = XFER_LEN;
    bulk[i]->callback = bulkCb;
    bulk[i]->context = nullptr;
    if (usb_host_transfer_submit(bulk[i]) != ESP_OK) return false;
  }
  return true;
}
void usbhost_stream_stop() { streaming = false; delay(100); }
