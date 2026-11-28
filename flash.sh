#!/bin/zsh
# Flash an Arduino build dir to the YD-ESP32-23. Stub loader and >256-byte blocks fail on this
# board/cable (bytes dropped), so: ROM loader, 256-byte blocks, uncompressed.
# usage: ./flash.sh <sketch dir>   (expects <sketch>/build from arduino-cli --output-dir)
set -e
S=${1:?sketch dir}; N=$(basename $S); B=$S/build
PORT=${PORT:-$(ls /dev/cu.usbmodem54E2* | head -1)}
PY=~/.espressif/python_env/idf6.0_py3.10_env/bin/python
BA=~/Library/Arduino15/packages/esp32/hardware/esp32/3.3.8/tools/partitions/boot_app0.bin
$PY $(dirname $0)/flash_small.py 0x100 --port $PORT --baud 460800 --no-stub write-flash --no-compress \
  0x0 $B/$N.ino.bootloader.bin 0x8000 $B/$N.ino.partitions.bin 0xe000 $BA 0x10000 $B/$N.ino.bin
