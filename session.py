# One serial session with the rtlprobe firmware (opening the port resets the board, so do all work in one go).
# ops:  g=<n|a>  f=<Hz>  r=<Hz>  cap=<bytes>:<file>  scan=<f0>:<f1>:<step>  wait=<s>
import serial, sys, time, glob, re
s = serial.Serial(glob.glob('/dev/cu.usbmodem54E2*')[0], 921600, timeout=0.3)
s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False
buf = b''
def pump(t=0.3):
    global buf
    t0 = time.time()
    while time.time() - t0 < t: buf += s.read(8192)
def wait_for(pat, timeout):
    global buf
    t0 = time.time()
    while time.time() - t0 < timeout:
        m = re.search(pat, buf)
        if m: r = m; buf = buf[m.end():]; return r
        buf += s.read(8192)
    return None
def cmd(c): s.write((c + '\n').encode())
if not wait_for(rb'stream start=1', 25):
    print(buf.decode('utf-8', 'replace')[-400:]); sys.exit('dongle/stream did not start')
print('stream up'); time.sleep(1.5); cmd('q'); pump(0.5); buf = b''
for op in sys.argv[1:]:
    k, v = op.split('=')
    if k in 'gfr':
        cmd('%s %s' % (k, v)); m = wait_for(rb'(gain|freq|rate)[^\n]*\n', 5); print(m.group(0).decode().strip() if m else k + ' no reply')
    elif k == 'wait': pump(float(v))
    elif k == 'scan':
        f0, f1, st = map(float, v.split(':')); f = f0; out = []
        while f <= f1 + 1:
            cmd('m %d' % f); m = wait_for(rb'PWR (\d+) ([-\d.]+) (-?\d+)\n', 5)
            out.append((f, float(m.group(2)) if m else -1)); f += st
        print('SCAN ' + ' '.join('%.2f:%.0f' % (a / 1e6, b) for a, b in out))
    elif k == 'cap':
        n, fn = v.split(':'); buf = b''; cmd('c ' + n)
        m = wait_for(rb'CAP (\d+) (\d+) (\d+)\n', 90)
        if not m: sys.exit('capture timeout')
        got, csum, ms = map(int, m.groups()); t0 = time.time()
        while len(buf) < got and time.time() - t0 < 120: buf += s.read(65536)
        data = buf[:got]; buf = buf[got:]
        open(fn, 'wb').write(data)
        print('cap %s: %d B in %d ms (%d B/s) copy %s' % (fn, got, ms, got * 1000 // max(ms, 1), 'OK' if sum(data) == csum and len(data) == got else 'CORRUPT'))
err = [l for l in buf.decode('utf-8', 'replace').splitlines() if 'PLL' in l or 'E (' in l]
if err: print('\n'.join(err[:5]))
