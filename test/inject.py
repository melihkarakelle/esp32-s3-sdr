#!/usr/bin/env python3
"""Play a u8 IQ file into the board in real time (port 1235 replaces the dongle samples), with the
on-board Meteor decoder switched on, and print the decoder status once a second.
usage: inject.py <iq.u8> [host=esp32-sdr.local] [samplerate=250000]"""
import sys, socket, time, json, urllib.request, threading
fn = sys.argv[1]; host = sys.argv[2] if len(sys.argv) > 2 else 'esp32-sdr.local'
fs = int(sys.argv[3]) if len(sys.argv) > 3 else 250000
get = lambda p: json.load(urllib.request.urlopen('http://%s%s' % (host, p), timeout=5))
# AUTO=1 in the environment: leave the decoder alone (the board's scheduler switches it)
import os
if not os.environ.get('AUTO'): get('/set?lrpt=0'); time.sleep(0.3); get('/set?lrpt=1')
data = open(fn, 'rb').read()
s = socket.create_connection((host, 1235)); s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
done = False
def status():
    while not done:
        try:
            j = get('/state'); l = j['lrpt']
            print('lock %d carrier %+6.0f Hz conf %4.1f | frames ok %4d bad %3d rs %4d | cpu demod %2d%% decode %2d%% | overruns %d softdrop %d | usb %d' % (
                l['lock'], l['carrier'], l['conf'], l['ok'], l['bad'], l['rs'], l['cpu1'], l['cpu2'], l['over'], l['sdrop'], j['usb']), flush=True)
        except Exception as e: print('status error', e, flush=True)
        time.sleep(1.5)
threading.Thread(target=status, daemon=True).start()
step = 2 * fs // 100          # 10 ms of samples
t0 = time.time(); sent = 0
while sent < len(data):
    s.sendall(data[sent:sent + step]); sent += step
    lag = sent / (2 * fs) - (time.time() - t0)
    if lag > 0: time.sleep(lag)
time.sleep(2.5); done = True; time.sleep(0.2); s.close()
j = get('/state')['lrpt']
print('FINAL frames ok %d bad %d rs %d (sent %.1f s = %d frames)' % (j['ok'], j['bad'], j['rs'], len(data) / (2 * fs), len(data) / (2 * fs) * 72000 / 8192))
