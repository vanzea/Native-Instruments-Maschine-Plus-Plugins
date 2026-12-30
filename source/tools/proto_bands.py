#!/usr/bin/env python3
"""Prototype of a 'band texture': white noise through N two-pole resonators, each band with its own bursty
level contour (log-normal, with a time constant), summed with weights. Tags the variants."""
import sys, os
import numpy as np
from scipy.signal import lfilter, resample_poly
import sherpa_onnx
MODEL = os.environ.get('VELDWERK_TAGGER', 'sherpa-onnx-ced-small-audio-tagging-2024-04-19')   # folder of the tagging model, see MEASURING.txt
SR = 48000
def norm(x):
    x = x * (10 ** (-23 / 20) / (float(np.sqrt(np.mean(x * x))) + 1e-9)); pk = float(np.abs(x).max())
    return (x * (0.98 / pk) if pk > 0.98 else x).astype(np.float32)
cfg = sherpa_onnx.AudioTaggingConfig(model=sherpa_onnx.AudioTaggingModelConfig(ced=os.path.join(MODEL, 'model.onnx'), num_threads=2, debug=False, provider='cpu'),
                                     labels=os.path.join(MODEL, 'class_labels_indices.csv'), top_k=527)
tagger = sherpa_onnx.AudioTagging(cfg)
def tag(x, labels, name):
    y = resample_poly(x, 1, 3).astype(np.float32); probs = []; names = [None] * 527
    for p in [y[j:j + 160000] for j in range(0, max(1, len(y) - 80000), 160000)]:
        s = tagger.create_stream(); s.accept_waveform(16000, norm(p)); v = np.zeros(527, dtype=np.float32)
        for e in tagger.compute(s, top_k=527): v[e.index] = e.prob; names[e.index] = e.name
        probs.append(v)
    m = np.stack(probs).mean(axis=0); idx = {n: q for q, n in enumerate(names) if n}; order = np.argsort(m)[::-1][:5]
    print('%-34s %s || %s' % (name, ' | '.join('%s %.2f' % (l, m[idx[l]]) for l in labels if l in idx), ', '.join('%s %.2f' % (names[q], m[q]) for q in order)))
# target band levels of the real river (centre Hz -> dB)
RIVER = [(182, -30.3), (267, -25.1), (392, -19.1), (575, -12.5), (844, -8.9), (1238, -6.9), (1817, -7.8), (2667, -8.8), (3915, -11.5), (5747, -12.5), (8435, -13.5), (12381, -17.3)]
def target_db(f, table=RIVER):
    lf = np.log([t[0] for t in table]); return np.interp(np.log(f), lf, [t[1] for t in table])
def texture(nb=20, flo=250., fhi=14000., sigma=.6, tau=.005, secs=30, seed=1, ctl=32, qmul=1., corr=0., table=RIVER, slow=0., tau_slow=.5):
    rng = np.random.default_rng(seed); n = int(secs * SR); w = rng.standard_normal(n)
    fc = flo * (fhi / flo) ** ((np.arange(nb) + .5) / nb); bw_oct = np.log2(fhi / flo) / nb
    q = qmul / (2 ** (bw_oct / 2) - 2 ** (-bw_oct / 2)); out = np.zeros(n)
    nc = n // ctl + 2; a = np.exp(-ctl / (tau * SR)); common = np.zeros(nc)
    def ou(a_, size):
        g = rng.standard_normal(size) * np.sqrt(1 - a_ * a_); return lfilter([1], [1, -a_], g)
    common = ou(a, nc); a2 = np.exp(-ctl / (tau_slow * SR))
    for k in range(nb):
        r = np.exp(-np.pi * fc[k] / (q * SR)); wk = 2 * np.pi * fc[k] / SR
        band = lfilter([1 - r], [1, -2 * r * np.cos(wk), r * r], w)
        band /= np.sqrt(np.mean(band ** 2))
        g = np.sqrt(1 - corr) * ou(a, nc) + np.sqrt(corr) * common
        e = np.exp(sigma * g + slow * ou(a2, nc)); e = np.repeat(e, ctl)[:n]
        e = lfilter([1 - np.exp(-1 / (.001 * SR))], [1, -np.exp(-1 / (.001 * SR))], e)        # 1 ms smoothing, as the engine would do
        out += band * e / np.sqrt(np.mean(e ** 2)) * 10 ** (target_db(fc[k], table) / 20) * np.sqrt(bw_oct * 2)
    return out
if __name__ == '__main__':
    L = ['Stream', 'Water', 'Waterfall', 'Gurgling', 'Trickle, dribble', 'Vehicle', 'Rain on surface', 'Pink noise']
    for name, kw in [('20 bands s.6 t5ms', {}), ('s0 (plain)', dict(sigma=0)), ('s.3', dict(sigma=.3)), ('s.9', dict(sigma=.9)), ('s1.2', dict(sigma=1.2)),
                     ('t2ms', dict(tau=.002)), ('t15ms', dict(tau=.015)), ('t50ms', dict(tau=.05)), ('12 bands', dict(nb=12)), ('32 bands', dict(nb=32)),
                     ('q x2', dict(qmul=2)), ('q x.5', dict(qmul=.5)), ('corr .5', dict(corr=.5)), ('s.9 t10 + slow .3', dict(sigma=.9, tau=.01, slow=.3)), ('32b s.9 t8', dict(nb=32, sigma=.9, tau=.008))]:
        tag(texture(**kw), L, name)
