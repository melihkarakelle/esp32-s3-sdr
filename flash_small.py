# esptool wrapper: smaller serial blocks (CH343 + macOS driver drops bytes in large bursts)
import sys, esptool
from esptool.targets import ESP32S3ROM
blk = int(sys.argv[1], 0)
ESP32S3ROM.FLASH_WRITE_SIZE = blk
ESP32S3ROM.ESP_RAM_BLOCK = blk
sys.argv = [sys.argv[0]] + sys.argv[2:]
esptool._main()
