#!/bin/zsh
python3 mkpage.py && \
arduino-cli compile -b esp32:esp32:esp32s3:FlashSize=16M,PSRAM=opi,PartitionScheme=app3M_fat9M_16MB --output-dir sdrbridge/build sdrbridge 

