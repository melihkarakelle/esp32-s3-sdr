// USB host probe: prints descriptors of whatever is plugged into the OTG port.
#include <Arduino.h>
extern "C" {
#include "usb/usb_host.h"
}

static usb_host_client_handle_t client;
static volatile uint8_t newAddr = 0;
static volatile bool gone = false;

static void clientCb(const usb_host_client_event_msg_t *msg, void *arg) {
  if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) newAddr = msg->new_dev.address;
  else gone = true;
}

static void printStr(const usb_str_desc_t *s, const char *label) {
  if (!s) return;
  Serial.printf("%s: ", label);
  for (int i = 0; i < (s->bLength - 2) / 2; i++) Serial.write((char)s->wData[i]);
  Serial.println();
}

static void libTask(void *) {
  while (true) {
    uint32_t flags;
    usb_host_lib_handle_events(portMAX_DELAY, &flags);
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\n== USB host probe ==");
  usb_host_config_t cfg = {};
  cfg.intr_flags = ESP_INTR_FLAG_LEVEL1;
  esp_err_t e = usb_host_install(&cfg);
  Serial.printf("usb_host_install: %s\n", esp_err_to_name(e));
  xTaskCreatePinnedToCore(libTask, "usblib", 4096, nullptr, 10, nullptr, 0);
  usb_host_client_config_t cc = {};
  cc.is_synchronous = false;
  cc.max_num_event_msg = 5;
  cc.async.client_event_callback = clientCb;
  e = usb_host_client_register(&cc, &client);
  Serial.printf("client_register: %s\nWaiting for device...\n", esp_err_to_name(e));
}

void loop() {
  usb_host_client_handle_events(client, pdMS_TO_TICKS(1000));
  static uint32_t last = 0;
  if (newAddr) {
    uint8_t a = newAddr; newAddr = 0;
    usb_device_handle_t dev;
    if (usb_host_device_open(client, a, &dev) != ESP_OK) { Serial.println("open failed"); return; }
    usb_device_info_t info;
    usb_host_device_info(dev, &info);
    const usb_device_desc_t *dd;
    usb_host_get_device_descriptor(dev, &dd);
    Serial.printf("NEW DEVICE addr=%d speed=%s VID=%04x PID=%04x bcdUSB=%04x class=%02x EP0=%d\n",
                  a, info.speed == USB_SPEED_FULL ? "FULL" : info.speed == USB_SPEED_LOW ? "LOW" : "HIGH",
                  dd->idVendor, dd->idProduct, dd->bcdUSB, dd->bDeviceClass, dd->bMaxPacketSize0);
    printStr(info.str_desc_manufacturer, "Manufacturer");
    printStr(info.str_desc_product, "Product");
    printStr(info.str_desc_serial_num, "Serial");
    const usb_config_desc_t *cd;
    usb_host_get_active_config_descriptor(dev, &cd);
    const uint8_t *p = (const uint8_t *)cd;
    for (int i = 0; i < cd->wTotalLength;) {
      uint8_t len = p[i], type = p[i + 1];
      if (len == 0) break;
      if (type == 2) Serial.printf("CONFIG ifaces=%d maxpower=%dmA\n", p[i + 4], p[i + 8] * 2);
      if (type == 4) Serial.printf(" IFACE %d alt=%d eps=%d class=%02x/%02x/%02x\n", p[i + 2], p[i + 3], p[i + 4], p[i + 5], p[i + 6], p[i + 7]);
      if (type == 5) Serial.printf("  EP %02x attr=%02x maxpkt=%d interval=%d\n", p[i + 2], p[i + 3], p[i + 4] | (p[i + 5] << 8), p[i + 6]);
      i += len;
    }
    Serial.println("DONE");
  }
  if (gone) { gone = false; Serial.println("DEVICE GONE"); }
  if (millis() - last > 5000) { last = millis(); Serial.println("...waiting"); }
}
