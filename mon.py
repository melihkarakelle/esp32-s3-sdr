# usage: mon.py <seconds> [cmd ...]  - reset board, print serial for N seconds, sending cmds 1/s after 8 s
import serial, sys, time, glob
s = serial.Serial(glob.glob('/dev/cu.usbmodem54E2*')[0], 921600, timeout=0.2)
s.dtr = False; s.rts = True; time.sleep(0.1); s.rts = False
t0 = time.time(); cmds = sys.argv[2:]; nxt = 8
while time.time() - t0 < float(sys.argv[1]):
    d = s.read(4096)
    if d: sys.stdout.write(d.decode('utf-8', 'replace')); sys.stdout.flush()
    if cmds and time.time() - t0 > nxt:
        c = cmds.pop(0); print('>>', c); s.write((c + '\n').encode()); nxt += 4
