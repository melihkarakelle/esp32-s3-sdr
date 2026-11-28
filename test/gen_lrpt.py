#!/usr/bin/env python3
"""Synthetic Meteor-M2 LRPT signal (OQPSK 72k) as u8 IQ, the exact inverse of the decoder chain:
CADU (sync + VCDU + RS(255,223) x4) -> scramble -> conv r=1/2 K=7 -> OQPSK with RRC -> channel.
usage: gen_lrpt.py out.u8 [seconds=20] [esn0_db=10] [freq_offset_hz=1800] [rms_lsb=20] [fs=250000]"""
import sys, numpy as np
out = sys.argv[1]
secs = float(sys.argv[2]) if len(sys.argv) > 2 else 20
esn0 = float(sys.argv[3]) if len(sys.argv) > 3 else 10
foff = float(sys.argv[4]) if len(sys.argv) > 4 else 1800
rms = float(sys.argv[5]) if len(sys.argv) > 5 else 20
fs = float(sys.argv[6]) if len(sys.argv) > 6 else 250000
drift = float(sys.argv[7]) if len(sys.argv) > 7 else 40.0
PH = float(sys.argv[8]) if len(sys.argv) > 8 else 0.7
RS, ALPHA = 72000.0, 0.6
rng = np.random.default_rng(1)

# GF(256), generator 0x187
exp = [1] * 255
for i in range(1, 255):
    t = exp[i - 1] << 1
    exp[i] = t ^ 0x187 if t > 255 else t
log = [0] * 256
for i, v in enumerate(exp): log[v] = i
mul = lambda a, b: 0 if a == 0 or b == 0 else exp[(log[a] + log[b]) % 255]
inv = lambda a: exp[(255 - log[a]) % 255]
zeros = [exp[((i + 112) * 11) % 255] for i in range(32)]
V = [[exp[(log[z] * j) % 255] for j in range(255)] for z in zeros]  # V[i][j] = z_i^j
# parity p (positions 223..254) solves A p = B d  ->  p = M d
A = [row[223:] + row[:223] for row in V]  # augmented [A | B], 32 x 255
for c in range(32):
    piv = next(r for r in range(c, 32) if A[r][c])
    A[c], A[piv] = A[piv], A[c]
    k = inv(A[c][c]); A[c] = [mul(x, k) for x in A[c]]
    for r in range(32):
        if r != c and A[r][c]:
            k = A[r][c]; A[r] = [x ^ mul(y, k) for x, y in zip(A[r], A[c])]
M = np.array([row[32:] for row in A], dtype=np.int32)  # 32 x 223
logM = np.where(M > 0, np.array(log)[M], -1)
EXP = np.array(exp + exp, dtype=np.uint8); LOG = np.array(log, dtype=np.int32)
def rs_parity(d):  # d: 223 bytes -> 32 parity bytes
    ld = LOG[d]
    prod = np.where((logM >= 0) & (d[None, :] > 0), EXP[(logM + ld[None, :]) % 255], 0).astype(np.uint8)
    return np.bitwise_xor.reduce(prod, axis=1)

# CCSDS pseudo-noise, as in the decoder
noise = np.zeros(255, np.uint8); st = 0xFF
for i in range(255):
    b = 0
    for _ in range(8):
        nb = (st >> 7 ^ st >> 5 ^ st >> 3 ^ st) & 1
        b = (b << 1 | (st & 1)) & 0xFF
        st = (st >> 1) | (nb << 7)
    noise[i] = b
pn = np.tile(noise, 4)

def image_packets():
    """MSU-MR style source packets for a test picture: 3 channels (APID 64/65/66), 14 packets of
    14 JPEG blocks per 8-pixel line, one shared sequence counter, plus one APID 70 packet per line."""
    import os
    from PIL import Image, ImageDraw, ImageFont
    W = 1568; H = int(os.environ.get('IMG_H', 96))
    src = os.environ['IMG']
    if src == 'test':
        im = Image.new('RGB', (W, H))
        x = np.arange(W)[None, :].repeat(H, 0); y = np.arange(H)[:, None].repeat(W, 1)
        px = np.stack([(x * 255 // W), (y * 255 // H), ((x // 56 + y // 24) % 2) * 160 + 40], -1).astype(np.uint8)
        im = Image.fromarray(px); d = ImageDraw.Draw(im)
        f = ImageFont.truetype('/System/Library/Fonts/Supplemental/Arial Bold.ttf', H * 2 // 3)
        d.text((W // 2, H // 2), 'ESP32-S3 SDR  METEOR TEST', font=f, fill=(255, 255, 255), anchor='mm', stroke_width=3, stroke_fill=(0, 0, 0))
    else:
        im = Image.open(src).convert('RGB'); im = im.resize((W, max(8, im.height * W // im.width // 8 * 8)))
        H = im.height
    px = np.asarray(im).astype(np.float64)
    np.save(out + '.image.npy', np.asarray(im))
    QT = np.array([[16,11,10,16,24,40,51,61],[12,12,14,19,26,58,60,55],[14,13,16,24,40,57,69,56],[14,17,22,29,51,87,80,62],
                   [18,22,37,56,68,109,103,77],[24,35,55,64,81,104,113,92],[49,64,78,87,103,121,120,101],[72,92,95,98,112,100,103,99]])
    q = 80; compr = 5000 // q if q < 50 else 200 - 2 * q
    Q = np.maximum(1, ((QT * compr // 50) + 1) // 2)
    ZZ = [0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,
          35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63]
    k = np.arange(8); C = np.cos((2 * k[None, :] + 1) * k[:, None] * np.pi / 16) * np.where(k[:, None] == 0, np.sqrt(1 / 8), 0.5)
    # Huffman tables (standard JPEG luminance), canonical codes
    dc_len = [2,3,3,3,3,3,4,5,6,7,8,9]; dc_code = [0b00,0b010,0b011,0b100,0b101,0b110,0b1110,0b11110,0b111110,0b1111110,0b11111110,0b111111110]
    ac_cnt = [0,0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125]
    ac_sym = [1,2,3,0,4,17,5,18,33,49,65,6,19,81,97,7,34,113,20,50,129,145,161,8,35,66,177,193,21,82,209,240,36,51,98,114,130,
              9,10,22,23,24,25,26,37,38,39,40,41,42,52,53,54,55,56,57,58,67,68,69,70,71,72,73,74,83,84,85,86,87,88,89,90,99,100,
              101,102,103,104,105,106,115,116,117,118,119,120,121,122,131,132,133,134,135,136,137,138,146,147,148,149,150,151,152,153,
              154,162,163,164,165,166,167,168,169,170,178,179,180,181,182,183,184,185,186,194,195,196,197,198,199,200,201,202,210,211,
              212,213,214,215,216,217,218,225,226,227,228,229,230,231,232,233,234,241,242,243,244,245,246,247,248,249,250]
    ac = {}; code = 0; i = 0
    for ln in range(2, 17):
        for _ in range(ac_cnt[ln]):
            ac[ac_sym[i]] = (code, ln); code += 1; i += 1
        code <<= 1
    def cat(v): return 0 if v == 0 else int(abs(v)).bit_length()
    def extra(v, c): return v if v > 0 else v + (1 << c) - 1
    class Bits:
        def __init__(s): s.v = 0; s.n = 0
        def put(s, val, n): s.v = (s.v << n) | (val & ((1 << n) - 1)); s.n += n
        def bytes(s):
            pad = (-s.n) % 8; return ((s.v << pad) | ((1 << pad) - 1)).to_bytes((s.n + pad) // 8, 'big') if s.n else b''
    pkts = []; seq = 0
    for line in range(H // 8):
        ms = 43200000 + line * 1220                       # onboard time of this line
        for chn in range(3):
            apid = 66 - chn                                # R -> 66, G -> 65, B -> 64
            for p in range(14):
                bw = Bits(); dc_prev = 0
                for m in range(14):
                    blk = px[line * 8:line * 8 + 8, (p * 14 + m) * 8:(p * 14 + m) * 8 + 8, chn] - 128.0
                    co = np.rint((C @ blk @ C.T) / Q).astype(int).reshape(-1)
                    zz = [int(co[ZZ[i]]) for i in range(64)]
                    d = zz[0] - dc_prev; dc_prev = zz[0]; c = cat(d)
                    bw.put(dc_code[c], dc_len[c])
                    if c: bw.put(extra(d, c), c)
                    run = 0; last = max([i for i in range(1, 64) if zz[i]], default=0)
                    for i in range(1, last + 1):
                        if zz[i] == 0: run += 1; continue
                        while run > 15: bw.put(*ac[0xF0]); run -= 16
                        c = cat(zz[i]); bw.put(*ac[(run << 4) | c]); bw.put(extra(zz[i], c), c); run = 0
                    if last < 63: bw.put(*ac[0x00])
                seg = bytes([p * 14, 0, 0, 0, 0, q]) + bw.bytes()
                pkts.append((apid, seq, ms, seg)); seq = (seq + 1) % 16384
        pkts.append((70, seq, ms, bytes(114))); seq = (seq + 1) % 16384
    stream = bytearray(); starts = []
    for apid, sq, ms, seg in pkts:
        data = bytes([0, 0]) + ms.to_bytes(4, 'big') + bytes([0, 0]) + seg     # timestamp: day, ms, us
        starts.append(len(stream))
        stream += bytes([0x08 | (apid >> 8), apid & 255, 0xC0 | (sq >> 8), sq & 255, (len(data) - 1) >> 8, (len(data) - 1) & 255]) + data
    return bytes(stream), starts

import os
if os.environ.get('IMG'):
    stream, starts = image_packets()
    lead = 12                                              # frames without packets while the receiver locks
    nframes = lead + (len(stream) + 881) // 882 + 3
    secs = (nframes - 1) * 8192 / RS
    starts = np.array(starts)
else:
    stream = None
    nframes = int(secs * RS / 8192) + 2
cadus = np.zeros((nframes, 1024), np.uint8)
for n in range(nframes):
    v = np.zeros(1020, np.uint8)
    v[0] = 0x40; v[1] = 0x05                      # version 1, spacecraft 0, virtual channel 5
    v[2:5] = [(n >> 16) & 255, (n >> 8) & 255, n & 255]
    if stream is None:
        v[8] = 0x07; v[9] = 0xFF                  # no M_PDU header in this frame
        v[10:892] = rng.integers(0, 256, 882)
    else:
        o = (n - lead) * 882                      # this frame carries stream[o : o+882]
        first = starts[(starts >= o) & (starts < o + 882)] if 0 <= o < len(stream) else []
        ptr = int(first[0] - o) if len(first) else 0x7FF
        v[8] = ptr >> 8; v[9] = ptr & 255
        if 0 <= o < len(stream):
            chunk = stream[o:o + 882]; v[10:10 + len(chunk)] = np.frombuffer(chunk, np.uint8)
    for i in range(4):
        v[892 + i::4] = rs_parity(v[i:892:4])
    cadus[n, :4] = [0x1A, 0xCF, 0xFC, 0x1D]
    cadus[n, 4:] = v ^ pn
np.save(out + '.cadu.npy', cadus)

bits = np.unpackbits(cadus.reshape(-1)).astype(np.uint8)
z = np.concatenate([np.zeros(6, np.uint8), bits])
b = lambda d: z[6 - d:len(z) - d]                 # input bit delayed by d
g1 = b(0) ^ b(1) ^ b(2) ^ b(3) ^ b(6)             # 0x79
g2 = b(0) ^ b(2) ^ b(3) ^ b(5) ^ b(6)             # 0x5B
import os
VAR = os.environ.get('VAR', '')
I = 1.0 - 2.0 * g2; Q = 1.0 - 2.0 * g1            # stream order: G2 then G1, bit 1 = negative
if 'S' in VAR: I, Q = Q, I

def rrc(t):                                       # t in symbols
    t = np.asarray(t, np.float64); o = np.empty_like(t)
    a = ALPHA; e = 1e-9
    z0 = np.abs(t) < e; z1 = np.abs(np.abs(t) - 1 / (4 * a)) < e; g = ~(z0 | z1)
    o[z0] = 1 - a + 4 * a / np.pi
    o[z1] = a / np.sqrt(2) * ((1 + 2 / np.pi) * np.sin(np.pi / (4 * a)) + (1 - 2 / np.pi) * np.cos(np.pi / (4 * a)))
    tg = t[g]
    o[g] = (np.sin(np.pi * tg * (1 - a)) + 4 * a * tg * np.cos(np.pi * tg * (1 + a))) / (np.pi * tg * (1 - (4 * a * tg) ** 2))
    return o

N = int(secs * fs); SPAN = 7
sig = np.zeros(N, np.complex128)
for s0 in range(0, N, 1 << 18):
    n = np.arange(s0, min(N, s0 + (1 << 18)))
    ts = n * RS / fs + SPAN                       # position in symbols (skip the first SPAN)
    k0 = np.floor(ts).astype(np.int64)
    acc_i = np.zeros(len(n)); acc_q = np.zeros(len(n))
    for m in range(-SPAN, SPAN + 2):
        k = k0 + m
        acc_i += I[k] * rrc(ts - k - (0.5 if 'D' in VAR else 0))
        acc_q += Q[k] * rrc(ts - k - (0 if 'D' in VAR else 0.5))   # one rail delayed by half a symbol
    sig[n] = acc_i + 1j * acc_q
t = np.arange(N) / fs
sig *= np.exp(1j * (2 * np.pi * (foff * t + 0.5 * drift * t * t) + PH))   # offset + drift (Hz/s)
ps = np.mean(np.abs(sig) ** 2)
sigma2 = ps * (fs / RS) / 10 ** (esn0 / 10)
sig += np.sqrt(sigma2 / 2) * (rng.standard_normal(N) + 1j * rng.standard_normal(N))
sig *= rms / np.sqrt(np.mean(np.abs(sig) ** 2))
iq = np.empty(2 * N, np.float64); iq[0::2] = sig.real; iq[1::2] = sig.imag
np.clip(np.round(iq + 127.4), 0, 255).astype(np.uint8).tofile(out)
print('%s: %.0f s, %d frames, Es/N0 %.1f dB, offset %+.0f Hz, rms %.0f LSB' % (out, secs, nframes, esn0, foff, rms))
