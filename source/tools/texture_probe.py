#!/usr/bin/env python3
"""What makes a recording sound like what it is, to the tagging model? Takes a real recording and rebuilds it
from noise at several levels of detail (same spectrum only; same loudness contour; the contour of each of N bands),
tags every version and prints statistics of the band envelopes. For measurement only.
   python3 -I tools/texture_probe.py <file> <start s> <seconds> <labels;...>"""
import sys, os
import numpy as np, soundfile as sf
from scipy.signal import resample_poly, butter, sosfiltfilt, hilbert
import sherpa_onnx
MODEL = os.environ.get('VELDWERK_TAGGER', 'sherpa-onnx-ced-small-audio-tagging-2024-04-19')   # folder of the tagging model, see MEASURING.txt
def norm(x):
    x = x * (10 ** (-23 / 20) / (float(np.sqrt(np.mean(x * x))) + 1e-9)); pk = float(np.abs(x).max())
    return (x * (0.98 / pk) if pk > 0.98 else x).astype(np.float32)
cfg = sherpa_onnx.AudioTaggingConfig(model=sherpa_onnx.AudioTaggingModelConfig(ced=os.path.join(MODEL, 'model.onnx'), num_threads=2, debug=False, provider='cpu'),
                                     labels=os.path.join(MODEL, 'class_labels_indices.csv'), top_k=527)
tagger = sherpa_onnx.AudioTagging(cfg)
def tag(x, sr, labels, name):
    from math import gcd
    g = gcd(16000, sr); y = resample_poly(x, 16000 // g, sr // g).astype(np.float32)
    probs = []; names = [None] * 527
    for p in ([y[j:j + 160000] for j in range(0, max(1, len(y) - 80000), 160000)] if len(y) > 160000 else [y]):
        s = tagger.create_stream(); s.accept_waveform(16000, norm(p)); v = np.zeros(527, dtype=np.float32)
        for e in tagger.compute(s, top_k=527): v[e.index] = e.prob; names[e.index] = e.name
        probs.append(v)
    m = np.stack(probs).mean(axis=0); idx = {n: q for q, n in enumerate(names) if n}; order = np.argsort(m)[::-1][:5]
    print('%-26s %s || %s' % (name, ' | '.join('%s %.2f' % (l, m[idx[l]]) for l in labels if l in idx), ', '.join('%s %.2f' % (names[q], m[q]) for q in order)))
def bands(n, lo=150., hi=15000.):
    e = lo * (hi / lo) ** (np.arange(n + 1) / n); return list(zip(e[:-1], e[1:]))
def split(x, sr, bl):
    out = []
    for lo, hi in bl:
        sos = butter(4, [lo / (sr / 2), min(.99, hi / (sr / 2))], btype='band', output='sos'); out.append(sosfiltfilt(sos, x))
    return np.array(out)
def envelope(b, sr, fc):
    e = np.abs(hilbert(b)); sos = butter(2, fc / (sr / 2), output='sos'); return np.maximum(sosfiltfilt(sos, e), 0)
def main():
    path, t0, secs, labels = sys.argv[1], float(sys.argv[2]), float(sys.argv[3]), [s.strip() for s in sys.argv[4].split(';')]
    x, sr = sf.read(path, dtype='float32', always_2d=True); x = x.mean(axis=1)[int(t0 * sr):int((t0 + secs) * sr)].astype(np.float64)
    rng = np.random.default_rng(1)
    tag(x, sr, labels, 'original')
    # 1. the same long-term spectrum, nothing else (stationary noise)
    X = np.abs(np.fft.rfft(x)); n = np.fft.irfft(X * np.exp(2j * np.pi * rng.random(len(X))), len(x)); tag(n, sr, labels, 'spectrum only')
    # 2. plus the loudness contour of the whole signal
    for fc in (20, 100):
        e = envelope(x, sr, fc); en = envelope(n, sr, fc); tag(n * e / (en + 1e-9), sr, labels, 'spectrum + contour %d Hz' % fc)
    # 3. the contour of each of N bands, on noise
    for nb, fc in ((6, 50), (12, 50), (24, 20), (24, 50), (24, 200), (48, 100)):
        bl = bands(nb); B = split(x, sr, bl); N = split(rng.standard_normal(len(x)), sr, bl); y = np.zeros(len(x))
        for k in range(nb):
            e = envelope(B[k], sr, fc); en = envelope(N[k], sr, fc); y += N[k] * e / (en + 1e-9)
        tag(y, sr, labels, '%d bands, contour %d Hz' % (nb, fc))
    # statistics of the band envelopes (12 bands, 100 Hz): variation, skew, how fast, how much the bands move together
    bl = bands(12); B = split(x, sr, bl); E = np.array([envelope(b, sr, 100) for b in B]); ds = E[:, ::max(1, sr // 400)]
    print('band centre Hz     ' + ' '.join('%6.0f' % np.sqrt(lo * hi) for lo, hi in bl))
    print('level dB           ' + ' '.join('%6.1f' % (10 * np.log10(np.mean(b ** 2) / np.mean(x ** 2) + 1e-12)) for b in B))
    cv = ds.std(axis=1) / ds.mean(axis=1); print('envelope std/mean  ' + ' '.join('%6.2f' % v for v in cv))
    sk = ((ds - ds.mean(axis=1, keepdims=True)) ** 3).mean(axis=1) / ds.std(axis=1) ** 3; print('envelope skew      ' + ' '.join('%6.2f' % v for v in sk))
    fr = np.fft.rfftfreq(ds.shape[1], 1 / 400.)
    P = np.abs(np.fft.rfft(ds - ds.mean(axis=1, keepdims=True), axis=1)) ** 2
    for lo, hi in ((.2, 1), (1, 4), (4, 16), (16, 64), (64, 200)):
        print('env. power %3g-%3g Hz ' % (lo, hi) + ' '.join('%6.2f' % v for v in P[:, (fr >= lo) & (fr < hi)].sum(axis=1) / P[:, fr > 0].sum(axis=1)))
    C = np.corrcoef(ds); print('corr. with next band ' + ' '.join('%6.2f' % C[k, k + 1] for k in range(11)))
    print('corr. 3 bands apart  ' + ' '.join('%6.2f' % C[k, k + 3] for k in range(9)))
main()
