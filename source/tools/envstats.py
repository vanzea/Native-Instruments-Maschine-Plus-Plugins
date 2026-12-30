#!/usr/bin/env python3
"""Statistics of the level contour of 12 bands (as texture_probe prints them), for a wav file or a prototype."""
import sys, os
import numpy as np, soundfile as sf
from scipy.signal import butter, sosfiltfilt, hilbert
def stats(x, sr, label):
    nb = 12; e = 150. * (15000. / 150.) ** (np.arange(nb + 1) / nb); B = []
    for lo, hi in zip(e[:-1], e[1:]):
        B.append(sosfiltfilt(butter(4, [lo / (sr / 2), min(.99, hi / (sr / 2))], btype='band', output='sos'), x))
    sos = butter(2, 100 / (sr / 2), output='sos'); E = np.array([np.maximum(sosfiltfilt(sos, np.abs(hilbert(b))), 0) for b in B]); ds = E[:, ::max(1, sr // 400)]
    print('== ' + label)
    print('band centre Hz        ' + ' '.join('%6.0f' % np.sqrt(lo * hi) for lo, hi in zip(e[:-1], e[1:])))
    print('level dB              ' + ' '.join('%6.1f' % (10 * np.log10(np.mean(b ** 2) / np.mean(x ** 2) + 1e-12)) for b in B))
    print('contour std/mean      ' + ' '.join('%6.2f' % v for v in ds.std(axis=1) / ds.mean(axis=1)))
    print('contour skew          ' + ' '.join('%6.2f' % v for v in ((ds - ds.mean(axis=1, keepdims=True)) ** 3).mean(axis=1) / ds.std(axis=1) ** 3))
    fr = np.fft.rfftfreq(ds.shape[1], 1 / 400.); P = np.abs(np.fft.rfft(ds - ds.mean(axis=1, keepdims=True), axis=1)) ** 2
    for lo, hi in ((.2, 1), (1, 4), (4, 16), (16, 64), (64, 200)):
        print('contour power %3g-%3g Hz ' % (lo, hi) + ' '.join('%6.2f' % v for v in P[:, (fr >= lo) & (fr < hi)].sum(axis=1) / P[:, fr > 0].sum(axis=1)))
    C = np.corrcoef(ds); print('corr. with next band  ' + ' '.join('%6.2f' % C[k, k + 1] for k in range(11)))
if __name__ == '__main__':
    for a in sys.argv[1:]:
        if a.startswith('cloud:') or a.startswith('bands:'):
            sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
            kw = eval('dict(' + a.split(':', 1)[1] + ')')
            if a.startswith('cloud:'):
                from proto_bubbles import cloud; stats(cloud(secs=20, **kw), 48000, a)
            else:
                from proto_bands import texture; stats(texture(secs=20, **kw), 48000, a)
        else:
            path, t0, secs = (a.split('@') + ['0', '30'])[:3] if '@' in a else (a, '0', '30')
            x, sr = sf.read(path, dtype='float32', always_2d=True); x = x.mean(axis=1)[int(float(t0) * sr):int((float(t0) + float(secs)) * sr)].astype(np.float64); stats(x, sr, os.path.basename(path))
