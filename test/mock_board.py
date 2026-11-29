#!/usr/bin/env python3
"""Serve the real web page with recorded data, for screenshots and UI work without the board.
Spectrum frames come from a u8 IQ file, the Meteor picture from a packet log fetched from the board.
usage: mock_board.py <iq.u8> <packet log> [port=8790]"""
import sys, os, json, time, struct, re, math, threading
import numpy as np
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler
D = os.path.dirname(os.path.abspath(__file__)) + '/..'
page = open(D + '/sdrbridge/page.h').read()
page = page[page.index('R"HTMLPAGE(') + 11:page.rindex(')HTMLPAGE"')].encode()
iq = np.fromfile(sys.argv[1], np.uint8).astype(np.float32) - 127.4
x = iq[0::2] + 1j * iq[1::2]
log = open(sys.argv[2], 'rb').read()
PORT = int(sys.argv[3]) if len(sys.argv) > 3 else 8790
N, AVG, RATE = 1024, 6, 250000
win = np.hanning(N); ref = (127 * N * 0.5) ** 2
st = {'freq': 137900000, 'gain': -1}
now0 = int(time.time())
def frames():
    pos, seq = 0, 0
    while True:
        acc = np.zeros(N)
        for _ in range(AVG):
            if pos + N > len(x): pos = 0
            seg = x[pos:pos + N]; pos += N * 2
            acc += np.abs(np.fft.fft((seg - seg.mean()) * win)) ** 2
        db = 10 * np.log10(np.fft.fftshift(acc) / (AVG * ref) + 1e-20)
        v = np.clip(np.round((db + 120) * 2), 0, 255).astype(np.uint8)
        seq += 1
        yield b'SP' + struct.pack('<HIIhH', N, st['freq'], RATE, st['gain'], seq & 0xFFFF) + v.tobytes()
def state():
    nxt = [[now0 + 3 * 3600 + 120, now0 + 3 * 3600 + 1020, 65, 13, 207], [now0 + 13 * 3600, now0 + 13 * 3600 + 900, 59, 150, 348],
           [now0 + 14 * 3600 + 3000, now0 + 14 * 3600 + 3850, 25, 200, 336], [now0 + 27 * 3600, now0 + 27 * 3600 + 920, 88, 15, 197]]
    return {'freq': st['freq'], 'rate': RATE, 'gain': st['gain'], 'gains': [0, 9, 14, 27, 37, 77, 87, 125, 144, 157, 166, 197, 207, 229, 254, 280, 297, 328, 338, 364, 372, 386, 402, 421, 434, 439, 445, 480, 496],
            'usb': 499712, 'drop': 0, 'clients': 0,
            'lrpt': {'on': 1, 'lock': 1, 'carrier': -1402, 'conf': 11.4, 'ok': 160, 'bad': 1, 'rs': 0, 'mpdu': 1260, 'over': 0, 'sdrop': 0, 'img': len(log), 'gen': 1, 'pk': 1260, 'full': 0, 'stk': 13048, 'okr': 4, 'badr': 0, 'cpu1': 58, 'cpu2': 59},
            'sched': {'time': int(time.time()), 'auto': 1, 'rec': 0, 'saving': 0, 'lat': 51.5, 'lon': 0.0, 'minel': 20, 'mf': 137900000, 'tle': now0 - 30000, 'tlefetched': now0 - 3000, 'fs': 9876, 'msg': 'saved 118 kB', 'next': nxt},
            'rssi': -45, 'snr': 9.5, 'sdr': 1, 'up': 5400}
class H(BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def send(self, body, ctype, extra=None):
        self.send_response(200); self.send_header('Content-Type', ctype); self.send_header('Content-Length', str(len(body)))
        for k, v in (extra or {}).items(): self.send_header(k, v)
        self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        p = self.path
        if p == '/' or p.startswith('/?'): return self.send(page, 'text/html; charset=utf-8')
        if p.startswith('/set'):
            m = re.search(r'[?&]f=(\d+)', p); st['freq'] = int(m.group(1)) if m else st['freq']
            return self.send(json.dumps(state()).encode(), 'application/json')
        if p.startswith('/state'): return self.send(json.dumps(state()).encode(), 'application/json')
        if p.startswith('/passes'): return self.send(json.dumps([{'id': now0 - 20000, 'los': now0 - 19100, 'el': 59, 'ok': 160, 'bad': 1, 'pk': 1260, 'bytes': len(log), 'freq': 137900000}]).encode(), 'application/json')
        if p.startswith('/lrpt.bin') or p.startswith('/pass.bin'):
            m = re.search(r'from=(\d+)', p); f = int(m.group(1)) if m else 0
            return self.send(log[f:f + 262144], 'application/octet-stream', {'X-Total': str(len(log)), 'X-Gen': '1'})
        if p.startswith('/stream'):
            self.send_response(200); self.send_header('Content-Type', 'application/octet-stream'); self.end_headers()
            try:
                for fr in frames(): self.wfile.write(fr); self.wfile.flush(); time.sleep(1 / 18)
            except (BrokenPipeError, ConnectionResetError): return
        self.send_error(404)
print('mock board on http://127.0.0.1:%d' % PORT, flush=True)
ThreadingHTTPServer(('127.0.0.1', PORT), H).serve_forever()
