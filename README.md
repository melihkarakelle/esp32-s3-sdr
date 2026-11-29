<div align="center">

# ESP32-S3 SDR

**An ESP32-S3 board that turns an RTL-SDR dongle into a Wi-Fi software-defined radio,<br>and decodes Meteor-M2 weather satellite pictures on its own.**

![ESP32-S3](https://img.shields.io/badge/ESP32--S3-N16R8-e7352c?logo=espressif&logoColor=white)
![RTL-SDR](https://img.shields.io/badge/RTL--SDR-R820T%20%2F%20R820T2-2b6cb0)
![Meteor-M2](https://img.shields.io/badge/Meteor--M2-LRPT%2072k-38a169)
![rtl_tcp](https://img.shields.io/badge/rtl__tcp-SatDump%20%C2%B7%20SDR%2B%2B-805ad5)
![License](https://img.shields.io/badge/license-GPL--2.0--or--later-informational)

<img src="docs/sdr_tab.jpg" alt="Spectrum and waterfall in the browser" width="100%">

</div>

No computer, no Raspberry Pi: the dongle plugs into the ESP32-S3's USB-OTG port, the board serves the
whole interface over Wi-Fi, and it can sit outside, wait for the satellite, record the pass and keep the
picture until you look at it.

---

## Contents

- [What it does](#what-it-does)
- [Screenshots](#screenshots)
- [Hardware](#hardware)
- [Install the firmware (no tools needed)](#install-the-firmware)
- [First start: Wi-Fi setup](#first-start-wi-fi-setup)
- [Using it](#using-it)
- [How it works](#how-it-works)
- [Limits](#limits)
- [Build from source](#build-from-source)
- [Testing without a satellite](#testing-without-a-satellite)
- [Troubleshooting](#troubleshooting)
- [Credits and licence](#credits-and-licence)

## What it does

| | |
| --- | --- |
| 📡 **Web SDR** | Live spectrum and waterfall computed on the board, click-to-tune, gain, presets, works on a phone |
| 🔌 **rtl_tcp server** | Port 1234, up to 3 clients: use the board as a network dongle for SatDump, SDR++, GQRX |
| 🛰️ **Meteor-M2 decoder** | OQPSK 72k demodulator, Viterbi and Reed-Solomon decoding in real time on the ESP32-S3 |
| 🖼️ **Pictures** | Colour composite and single channels, rotate, save as PNG, built while the satellite passes |
| 🗓️ **Pass schedule** | Orbit data from Celestrak, pass prediction on the board, optional auto-record |
| 💾 **Storage** | Each pass saved to the board's flash (about 10 MB), kept across power cuts, oldest removed when full |
| 💡 **Status LED** | SDR mode: green, brighter with signal. Meteor mode: blue waiting, yellow frames with gaps, green clean frames |
| 📶 **Wi-Fi setup** | Own setup access point on first start, no software to install |

## Screenshots

<table>
<tr>
<td width="62%"><img src="docs/meteor_tab.jpg" alt="Meteor tab"></td>
<td width="38%"><img src="docs/phone_sdr.jpg" alt="Phone view"></td>
</tr>
<tr>
<td><b>Meteor tab</b>: decoder status, picture, upcoming passes, saved passes, board load</td>
<td><b>Phone</b>: the same interface on a small screen</td>
</tr>
</table>

<p align="center"><img src="docs/decoded_test_image.png" alt="Picture decoded by the board" width="100%"><br>
<sub>A test picture sent through a simulated Meteor signal (7 dB, Doppler shift), decoded by the board in real time and rebuilt in the browser:
1260 of 1260 packets, 42.7 dB PSNR against the original.</sub></p>

> The screenshots were taken with recorded and synthetic signals. A real satellite pass will be added here
> once one has been received.

## Hardware

| Part | Notes |
| --- | --- |
| **ESP32-S3 board, 16 MB flash, 8 MB octal PSRAM (N16R8)** with two USB-C ports | Tested on a YD-ESP32-23 ("ESP32-S3-DevKitC-1 N16R8" clone). One port is the USB-UART (power, flashing), the other the native USB-OTG port |
| **RTL-SDR dongle** with R820T / R820T2 tuner | Any RTL2832U dongle should work; tested with a generic RTL2838 + R820T |
| **USB-C OTG adapter** | USB-C plug to USB-A socket for the dongle |
| **5 V supply, 1 A or more** | The dongle draws about 300 mA |
| **Antenna** | 137 MHz V-dipole for Meteor (below), anything for general listening |

**Board jumpers (YD boards):** the small solder pads ship open.
`USB-OTG` must be bridged so the OTG port gives the dongle 5 V. `RGB` must be bridged for the status LED
(WS2812 on GPIO48; GPIO38 is driven too for boards that use it). `IN-OUT` is not needed.

### The simplest Meteor antenna: a V-dipole

```
     53 cm                     53 cm
        \                       /
         \        120°         /
          \___________________/
             coax: core | shield
                    |
                 to the SDR
```

Two stiff wires of 53 cm, opened to 120°, held **horizontal**, with the open side of the V pointing north
or south, at least a metre off the ground with a clear view of the sky. Keep the dongle and antenna a few
metres away from the ESP32 board: the board's own USB clock leaks harmonics near 132 and 144 MHz.

## Install the firmware

Download `esp32-s3-sdr-full.bin` from the [latest release](../../releases/latest).

### Option A: in the browser (Chrome or Edge, nothing to install)

1. Plug the board's **UART** USB-C port (not the OTG one) into the computer.
2. Open **https://espressif.github.io/esptool-js/**
3. Baud rate `115200`, press **Connect**, pick the board's serial port.
4. Flash address **`0x0`**, choose `esp32-s3-sdr-full.bin`, press **Program**.
5. When it finishes, press the board's **RST** button.

### Option B: command line

```bash
pip install esptool
esptool --chip esp32s3 --baud 460800 write-flash 0x0 esp32-s3-sdr-full.bin
```

<details>
<summary>Separate images (update the app only and keep Wi-Fi settings and saved passes)</summary>

| File | Address |
| --- | --- |
| `bootloader.bin` | `0x0` |
| `partitions.bin` | `0x8000` |
| `boot_app0.bin` | `0xe000` |
| `esp32-s3-sdr-app.bin` | `0x10000` |

To update an installed board, writing only `esp32-s3-sdr-app.bin` at `0x10000` is enough.
The partition table is `app3M_fat9M_16MB` (3 MB app, 9 MB FAT for saved passes).
</details>

## First start: Wi-Fi setup

1. Power the board. With no network stored it opens its own Wi-Fi network:
   **`ESP32-S3-SDR-Setup`**, password **`esp32sdr`**.
2. Join it with a phone or laptop. The setup page opens by itself (or go to `http://192.168.4.1`).
3. Pick your network (2.4 GHz only), enter the password, **Save and restart**.
4. Rejoin your own network and open **http://esp32-sdr.local** (or the board's IP from your router).

Wi-Fi details are stored on the board only, never in the firmware file. They can be changed later under
**Link → Wi-Fi settings**. If the stored network is down (for example the router is still starting after a
power cut), the setup network appears and the board retries every five minutes.

<details>
<summary>Setting Wi-Fi over USB instead</summary>

Send `w <network>\t<password>` (a tab between the two) at 921600 baud on the UART port, or put
`WIFI_SSID=` and `WIFI_PASS=` in `secret/wifi.env.txt` and run `python setwifi.py`.
</details>

## Using it

**SDR tab**: drag or scroll the big frequency digits, click the waterfall to tune, choose a preset, set the
gain. The view is 250 kHz wide (300 kHz possible).

**Meteor tab**

1. Enter your latitude and longitude once and press **Save location**: the next passes appear.
2. Turn on **Auto-record**: the board tunes, decodes and saves every pass above the minimum elevation by itself.
3. Or press **Start decoder** during a pass. Lines appear in the picture as they are decoded.
4. Old passes are under **Saved passes**: **View**, **Save PNG**, **Delete**.

Meteor-M2 4 (137.900 MHz) is tracked. Passes over Europe come several times a day; ones above 40° give
the best pictures. Daytime passes show the visible channels, night passes only infrared.

**With desktop software**: point SatDump, SDR++ or GQRX at `esp32-sdr.local:1234` as an *RTL-TCP* source,
sample rate 250 000.

## How it works

```mermaid
flowchart LR
    A[Antenna] --> B[RTL-SDR<br>R820T + RTL2832U]
    B -- "USB full-speed<br>250 ksps IQ" --> C[ESP32-S3<br>USB host + librtlsdr]
    C --> R[(IQ ring buffer<br>PSRAM)]
    R --> S[Spectrum FFT]
    R --> T[rtl_tcp :1234]
    R --> D["Meteor receiver (core 1)<br>acquisition · RRC · PLL · timing"]
    D -- soft symbols --> F["Frame decoder (core 0)<br>sync · Viterbi · Reed-Solomon"]
    F --> P[(Image packets<br>PSRAM → flash)]
    O[Orbit data · NTP] --> Q[Pass scheduler] --> D
    S --> W((Browser))
    P -- "/lrpt.bin" --> W
    W --> J[JPEG decode<br>picture in the page]
```

- The board is a USB host for the dongle: `librtlsdr` runs on top of the ESP-IDF USB host stack, with the
  dongle switched to 64-byte bulk packets because the ESP32-S3 OTG port is full-speed only.
- The Meteor receiver finds the carrier by squaring the signal (two spectral lines at ±symbol rate), then
  locks a PLL and an M&M timing loop. On the board it uses about 60 % of one core; frame decoding about 60 %
  of the other.
- Pictures are not decoded on the board: three full-resolution channels would need ~28 MB, the compressed
  packets ~5 MB per pass. The browser does the JPEG part when you open the page.
- Pass times come from a small orbit predictor (TLE with J2 terms), within 2 seconds of SGP4 over five days.

## Limits

- **300 kHz maximum bandwidth.** The ESP32-S3 USB port is full-speed (12 Mbit/s): wider signals such as
  ADS-B (2 Msps) or broadcast DAB are out of reach. An ESP32-P4 with high-speed USB would lift this.
- **One mode at a time.** While Meteor decoding runs, the spectrum view pauses.
- **Meteor 72k mode only.** The 80k interleaved mode is in the code but not switched on.
- **No authentication.** Anyone on your network can use the page. Keep it on a trusted network.
- **Not yet tried on a real pass.** Everything was verified with recorded and synthetic signals; real-sky
  results will follow.

## Build from source

Arduino core for ESP32 3.3.x, `arduino-cli`, Python 3, Node (only for the test tools).

```bash
./sync_lrpt.sh            # copy the portable receiver (lrpt/, orbit/) into the sketch
python3 mkpage.py         # embed web/index.html + web/lrptimg.js as sdrbridge/page.h
arduino-cli compile -b esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB \
  --output-dir sdrbridge/build sdrbridge
./flash.sh sdrbridge      # or esptool, see above
```

| Path | Contents |
| --- | --- |
| `sdrbridge/` | Firmware: USB host layer, web server, rtl_tcp, decoder tasks, scheduler, Wi-Fi setup |
| `lrpt/` | Portable C receiver (acquisition, demodulator, frame decoder, packet log) with a host test |
| `orbit/` | Pass predictor with a host test |
| `web/` | Page source (`index.html`, `lrptimg.js` image decoder) |
| `test/` | Synthetic LRPT generator, replay into the board, log decoding, image comparison, mock board server |
| `rtlprobe/`, `usbprobe/` | Early bring-up sketches |

## Testing without a satellite

```bash
lrpt/host/build.sh
IMG=test IMG_H=240 python3 test/gen_lrpt.py samples/img.u8 0 7 -1800 20 250000 35   # signal carrying a picture
lrpt/host/lrpt_host samples/img.u8 250000 8 2 x 1 samples/img.log                  # decode on the computer
python3 test/inject.py samples/img.u8                                              # or replay into the board
python3 test/fetch_log.py samples/board.log && node test/decode_log.js samples/board.log samples/board
python3 test/compare_img.py samples/board samples/img.u8.image.npy out.png
python3 test/mock_board.py samples/img.u8 samples/board.log                       # the UI without a board
```

`test/inject.py` sends IQ to port 1235, which replaces the dongle's samples while it is connected.

## Troubleshooting

| Problem | Fix |
| --- | --- |
| Flashing stops with `Failed to write to target RAM` or `invalid message` | Some boards and cables drop bytes. Try another cable, `--baud 115200`, or `--no-stub`. `flash.sh` uses the ROM loader with 256-byte blocks, which always worked here |
| `waiting for dongle... no device` on the serial port | The OTG port gives no 5 V: bridge `USB-OTG` (YD boards) or use a powered OTG hub; unplug and replug the dongle |
| LED stays dark | Bridge the `RGB` pad |
| Page does not open at `esp32-sdr.local` | Use the board's IP (router list or the serial log at 921600 baud). Some Android phones do not resolve `.local` names |
| Spectrum shows lines at 96, 108, 132, 144 MHz | Harmonics of the board's 12 MHz USB clock. Move the dongle and antenna away from the board |
| Meteor tab shows "searching" with no antenna | Normal: the board's own noise near 137.9 MHz looks a little like a carrier. Only Reed-Solomon-checked frames count as received |

## Credits and licence

- **librtlsdr** (Osmocom), GPL-2.0-or-later, patched for the ESP32 USB host stack: `sdrbridge/src/rtl`
- **meteor_demod** and **meteor_decode** by dbdexter-dev, MIT: `lrpt/demod`, `lrpt/decode`, with fixes
  (8 lock states in the frame correlator, defined behaviour in the sine lookup, no large stack buffers,
  single-precision hot paths, coarse carrier acquisition instead of the blind sweep)
- Orbit data: [Celestrak](https://celestrak.org)

Because the firmware includes librtlsdr, the project as a whole is released under the
**GNU General Public License v2 or later** ([LICENSE](LICENSE)). The MIT-licensed parts keep their own notices.
