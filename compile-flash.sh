#!/bin/zsh
# compile and then flash the ESP32

python3 mkpage.py && \
arduino-cli compile -b esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB --output-dir sdrbridge/build sdrbridge && \
#esptool --port /dev/ttyACM1 --baud 921600 --no-stub write_flash --no-compress 0x10000 ~/projects/ESP32/esp32-s3-sdr/sdrbridge/build/sdrbridge.ino.bin
esptool --port /dev/ttyACM1 --baud 921600 --no-stub write_flash --no-compress 0x10000 ${PWD:A}/sdrbridge/build/sdrbridge.ino.bin

