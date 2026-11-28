# rtl_tcp client test: throughput over Wi-Fi, then tune to 96.05 MHz and look for the 96.000 MHz
# board harmonic at -50 kHz (proves commands + IQ integrity end to end).
import socket, struct, time, sys
import numpy as np
host = sys.argv[1] if len(sys.argv) > 1 else 'esp32-sdr.local'
s = socket.create_connection((host, 1234), timeout=10)
def cmd(c, v): s.sendall(struct.pack('>BI', c, v))
def rx(n):
    b = bytearray()
    while len(b) < n:
        d = s.recv(65536)
        if not d: raise SystemExit('connection closed')
        b += d
    return bytes(b)
h = rx(12); print('header', h[:4], 'tuner', h[7], 'gains', h[11])
cmd(2, 250000); cmd(3, 1); cmd(4, 496); cmd(1, 96050000)
rx(300000)  # settle
secs = float(sys.argv[2]) if len(sys.argv) > 2 else 20
t = time.time(); n = 0; worst = 0; last = t
while time.time() - t < secs:
    d = s.recv(65536); n += len(d); now = time.time(); worst = max(worst, now - last); last = now
dt = time.time() - t
print('net %.0f B/s over %.0f s (want 500000), longest gap %.0f ms' % (n / dt, dt, worst * 1000))
d = np.frombuffer(rx(1000000), dtype=np.uint8).astype(np.float32)
x = (d[0::2] - d[0::2].mean()) + 1j * (d[1::2] - d[1::2].mean())
N = 1024; k = len(x) // N
P = (np.abs(np.fft.fftshift(np.fft.fft(x[:k * N].reshape(k, N) * np.hanning(N), axis=1), axes=1)) ** 2).mean(0)
f = np.fft.fftshift(np.fft.fftfreq(N, 1 / 250e3)) / 1e3; P[np.abs(f) < 1] = 0; i = np.argmax(P)
print('strongest line %+.1f kHz (expect -50.0), %.1f dB over median' % (f[i], 10 * np.log10(P[i] / np.median(P))))
