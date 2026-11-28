# ESP32-S3 SDR

An ESP32-S3 board (YD-ESP32-23, N16R8) used as USB host for an RTL-SDR dongle (RTL2832U + R820T) on its
USB-OTG port. The board serves a web UI and can decode Meteor-M2 LRPT weather satellite images by itself.

## What it does

- **SDR tab**: live spectrum and waterfall computed on the board, tuning, gain, presets.
- **rtl_tcp server** on port 1234 for SatDump, SDR++ and similar (up to 3 clients).
- **Meteor tab**: OQPSK 72k demodulator, Viterbi + Reed-Solomon frame decoder and image packet store
  running on the board in real time; the picture is assembled in the browser. Pass prediction, optional
  auto-record, and passes saved to the on-board flash file system.
- On-board RGB LED: signal level in SDR mode, decode status in Meteor mode.

The ESP32-S3 USB port is full-speed only, so lossless sample rates stop at 300 ksps.

## Layout

| Path | Contents |
| --- | --- |
| `sdrbridge/` | The firmware (Arduino sketch). `src/rtl` = librtlsdr, `src/lrpt` and `src/orbit` = copies made by `sync_lrpt.sh` |
| `lrpt/` | Portable C receiver: `rx.c`, `acq.c` (carrier acquisition), `demod/`, `decode/`, `imglog.c`; host test in `lrpt/host` |
| `orbit/` | Small pass predictor (TLE + J2 secular terms) with a host test |
| `web/` | Page source (`index.html`, `lrptimg.js`); `mkpage.py` embeds it as `sdrbridge/page.h` |
| `test/` | Synthetic LRPT signal generator, replay into the board, log decoding and comparison tools |
| `rtlprobe/`, `usbprobe/` | Early bring-up sketches (USB enumeration, serial-only IQ capture) |

## Build and flash

```bash
./sync_lrpt.sh && python3 mkpage.py
arduino-cli compile -b esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB --output-dir sdrbridge/build sdrbridge
./flash.sh sdrbridge
```

`flash.sh` uses the ROM loader with 256-byte blocks: the stub loader and larger blocks fail on this board.
Wi-Fi settings go in `secret/wifi.env.txt` (`WIFI_SSID`, `WIFI_PASS`, optional `LAT`, `LON`) and are sent to
the board with `python setwifi.py`; nothing secret is compiled into the firmware.

## Testing without a satellite

```bash
lrpt/host/build.sh
IMG=test IMG_H=240 python3 test/gen_lrpt.py samples/img.u8 0 7 -1800 20 250000 35   # signal carrying a test picture
python3 test/inject.py samples/img.u8                                              # replay into the board
python3 test/fetch_log.py samples/board.log && node test/decode_log.js samples/board.log samples/board
python3 test/compare_img.py samples/board samples/img.u8.image.npy out.png
```

## Third-party code

- `sdrbridge/src/rtl`, `rtlprobe/src/rtl`: librtlsdr (osmocom), GPL-2.0, patched for the ESP32 USB host stack.
- `lrpt/demod`, `lrpt/decode`: meteor_demod and meteor_decode by dbdexter-dev, MIT, with fixes listed in the
  commit history (8 lock states in the frame correlator, defined behaviour in the sine lookup, no large
  stack buffers, single-precision hot paths).
