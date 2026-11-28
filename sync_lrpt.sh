#!/bin/zsh
# Copy the portable LRPT receiver sources into the sketch (Arduino only compiles files under the sketch).
cd $(dirname $0)
rm -rf sdrbridge/src/lrpt && mkdir -p sdrbridge/src/lrpt
rsync -a --exclude host --exclude '*.o' lrpt/ sdrbridge/src/lrpt/
echo "synced $(find sdrbridge/src/lrpt -name '*.c' | wc -l | tr -d ' ') C files"
mkdir -p sdrbridge/src/orbit && cp orbit/orbit.c orbit/orbit.h sdrbridge/src/orbit/
