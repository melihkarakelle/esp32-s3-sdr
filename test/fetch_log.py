# Download the image packet log from the board. usage: fetch_log.py <out> [host]
import sys, urllib.request
host = sys.argv[2] if len(sys.argv) > 2 else 'esp32-sdr.local'; data = b''
while True:
    r = urllib.request.urlopen('http://%s/lrpt.bin?from=%d' % (host, len(data)), timeout=10); b = r.read(); total = int(r.headers['X-Total'])
    data += b
    if not b or len(data) >= total: break
open(sys.argv[1], 'wb').write(data); print('log', len(data), 'bytes of', total)
