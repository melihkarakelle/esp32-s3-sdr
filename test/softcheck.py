# Analyse a soft-symbol dump: rail quality and where/how the sync word appears.
import sys, numpy as np
s = np.fromfile(sys.argv[1], dtype=np.int8).astype(np.int32)
print('soft n', len(s), ' |I| mean %.0f std %.0f   |Q| mean %.0f std %.0f' % (np.abs(s[0::2]).mean(), np.abs(s[0::2]).std(), np.abs(s[1::2]).mean(), np.abs(s[1::2]).std()))
sync = 0x1ACFFC1D; st = 0; bits = []
par = lambda x: bin(x).count('1') & 1
for i in range(31, -1, -1):
    st = ((st >> 1) | (((sync >> i) & 1) << 6)) & 0x7f
    bits += [par(st & 0x5B), par(st & 0x79)]   # stream order: G2, G1
ref = np.array(bits)[12:]; L = len(ref)        # first 6 input bits depend on the previous frame
h = 1.0 - 2.0 * (s[:400000] < 0)
def best(pat, name):
    c = np.correlate(h, 1.0 - 2.0 * pat, 'valid'); i = np.argmax(np.abs(c))
    hits = np.flatnonzero(np.abs(c) >= L - 3)
    print('%-22s best %2d/%d  hits %3d  spacing %s  offsets mod 2: %s' % (name, abs(c[i]), L, len(hits), sorted(set(np.diff(hits)))[:4], sorted(set(hits % 2))))
alt = ref.copy(); alt[0::2] ^= 1
sw = ref.reshape(-1, 2)[:, ::-1].reshape(-1); swa = sw.copy(); swa[0::2] ^= 1
best(ref, 'plain'); best(alt, 'alternate bits inverted'); best(sw, 'pairs swapped'); best(swa, 'swapped + alt inverted')
