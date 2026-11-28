# Compare decoded channel planes with the picture the generator sent. usage: compare_img.py <prefix> <image.npy> [out.png]
import sys, numpy as np
from PIL import Image
ref = np.load(sys.argv[2]); H = ref.shape[0]; planes = []
for chn, apid in enumerate((66, 65, 64)):
    try: d = np.fromfile('%s.%d.gray' % (sys.argv[1], apid), np.uint8).reshape(-1, 1568)
    except FileNotFoundError: print('APID', apid, 'missing'); planes.append(np.zeros((H, 1568), np.uint8)); continue
    h = min(H, d.shape[0]); a = d[:h].astype(float); b = ref[:h, :, chn].astype(float)
    mse = np.mean((a - b) ** 2); black = np.mean(d[:h].reshape(h // 8, 8, 196, 8).max((1, 3)) == 0) * 100
    print('APID %d: %d of %d lines, PSNR %.1f dB, empty blocks %.1f%%' % (apid, d.shape[0], H, 10 * np.log10(255 ** 2 / max(mse, 1e-9)), black))
    p = np.zeros((H, 1568), np.uint8); p[:h] = d[:h]; planes.append(p)
if len(sys.argv) > 3: Image.fromarray(np.stack(planes, -1)).save(sys.argv[3]); print('saved', sys.argv[3])
