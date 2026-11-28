# Send Wi-Fi settings from secret/wifi.env.txt to the board (stored in its flash), then show its IP.
import serial, glob, time, os, re
env = dict(l.strip().split('=', 1) for l in open(os.path.join(os.path.dirname(__file__), 'secret/wifi.env.txt')) if '=' in l and not l.startswith('#'))
if not env.get('WIFI_SSID'): raise SystemExit('fill in secret/wifi.env.txt first')
s = serial.Serial(glob.glob('/dev/cu.usbmodem54E2*')[0], 921600, timeout=0.3)
s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False
time.sleep(2.5); s.reset_input_buffer()
s.write(('w %s\t%s\n' % (env['WIFI_SSID'], env['WIFI_PASS'])).encode())
buf = b''; t = time.time()
while time.time() - t < 30:
    buf += s.read(4096)
    m = re.search(rb'WIFI (ok ip [\d.]+ rssi -?\d+|connect failed)', buf)
    if m: print(m.group(0).decode()); break
else: print('no answer from board')
