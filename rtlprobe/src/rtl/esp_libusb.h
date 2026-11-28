/* Minimal libusb stand-in for librtlsdr on the ESP32-S3 USB host stack. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

struct libusb_device_handle;
struct libusb_transfer;
typedef struct libusb_context libusb_context;
typedef struct libusb_device libusb_device;
struct libusb_device_descriptor { uint16_t idVendor, idProduct; };

#define LIBUSB_REQUEST_TYPE_VENDOR 0x40
#define LIBUSB_ENDPOINT_IN 0x80
#define LIBUSB_ENDPOINT_OUT 0x00

int libusb_control_transfer(struct libusb_device_handle *h, uint8_t bmRequestType, uint8_t bRequest,
                            uint16_t wValue, uint16_t wIndex, unsigned char *data, uint16_t wLength,
                            unsigned int timeout);
int libusb_bulk_transfer(struct libusb_device_handle *h, unsigned char ep, unsigned char *data, int length,
                         int *transferred, unsigned int timeout);

/* provided by the sketch's host layer */
struct libusb_device_handle *esp_usb_devh(void);
int esp_usb_strings(char *manufact, char *product, char *serial);

#define libusb_reset_device(h) ((void)0)
#define libusb_close(h) ((void)0)
#define libusb_exit(c) ((void)0)
#define libusb_release_interface(h, i) ((void)0)
#define libusb_attach_kernel_driver(h, i) (0)

#ifdef __cplusplus
}
#endif
