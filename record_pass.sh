#!/bin/zsh
# Receive a Meteor M2-x LRPT pass live from the ESP32 SDR bridge and decode it with SatDump.
# usage: ./record_pass.sh [minutes=15] [frequency_Hz=137.9e6]
# Images land in passes/<date>/ (MSU-MR folder) when the pass ends.
MIN=${1:-15}; FREQ=${2:-137.9e6}
OUT=$(dirname $0)/passes/$(date +%Y-%m-%d_%H%M)
mkdir -p $OUT
/Applications/SatDump.app/Contents/MacOS/satdump live meteor_m2-x_lrpt $OUT --source rtltcp \
  --ip_address ${SDR_HOST:-esp32-sdr.local} --port 1234 --samplerate 250e3 --frequency $FREQ \
  --gain ${GAIN:-49} --timeout $((MIN * 60))
echo "output: $OUT"
