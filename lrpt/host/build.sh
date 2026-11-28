#!/bin/zsh
# Build the host test (own build, the reference projects' build files are not used).
cd $(dirname $0)/..
cc -O2 -DNDEBUG -Wno-everything -o host/lrpt_host host/lrpt_host.c demod/demod.c demod/dsp/*.c acq.c rx.c imglog.c \
  decode/decode.c decode/utils.c decode/correlator/*.c decode/ecc/*.c decode/protocol/*.c decode/parser/*.c \
  decode/jpeg/*.c decode/diffcode/*.c decode/deinterleave/*.c decode/math/*.c -lm 2>&1 | grep -E "error|undefined|Undefined" | head -20
ls -la host/lrpt_host | awk '{print "built", $5, "bytes"}'
