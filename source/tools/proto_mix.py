#!/usr/bin/env python3
"""Prototype: a steady floor of noise with the river's colour, plus a sparse cloud of true bubbles on top."""
import sys, os
import numpy as np
from scipy.signal import lfilter
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from proto_bands import tag, SR, RIVER, target_db
def floor(secs=30, seed=1, table=RIVER, tilt=0.):
    rng = np.random.default_rng(seed); n = int(secs * SR); X = np.fft.rfft(rng.standard_normal(n)); f = np.fft.rfftfreq(n, 1 / SR)
    g = np.zeros(len(f)); m = f > 60
    lf = np.log([t[0] for t in table]); db = [t[1] for t in table]
    gdb = np.interp(np.log(f[m]), lf, db, left=-60, right=db[-1] - 12) - 10 * np.log10(f[m] / 1000.) + tilt * np.log2(f[m] / 1000.)   # band level -> density
    g[m] = 10 ** (gdb / 20); x = np.fft.irfft(X * g, n); return x / np.sqrt(np.mean(x ** 2))
def bubbles(rate=600., flo=500., fhi=8000., secs=30, seed=2, xi=.1, alpha=.3, dmul=1., pol=False):
    rng = np.random.default_rng(seed); n = int(secs * SR); out = np.zeros(n + SR)
    m = rng.poisson(rate * secs)
    for i in range(m):
        f = flo * (fhi / flo) ** rng.random(); d = (.0433 * f + .001386 * f ** 1.5) * dmul; L = int(min(.25, 5. / d) * SR); t = np.arange(L) / SR
        u = rng.random(); a = (.15 + .85 * u * u) * (1000. / f) ** alpha * (-1 if (pol and rng.random() < .5) else 1)
        ph = 2 * np.pi * f * (t + .5 * xi * d * t * t)          # the pitch rises as the bubble nears the surface
        p = rng.integers(0, n); out[p:p + L] += a * np.sin(ph) * np.exp(-d * t)
    out = out[:n]; return out / np.sqrt(np.mean(out ** 2) + 1e-12)
if __name__ == '__main__':
    L = ['Stream', 'Water', 'Waterfall', 'Gurgling', 'Trickle, dribble', 'Pour', 'Engine', 'Rain on surface', 'Pink noise']
    fl = floor(); tag(fl, L, 'floor only')
    for rate in (150, 600, 2400):
        b = bubbles(rate=rate)
        for rel in (-12, -6, 0):
            tag(fl + b * 10 ** (rel / 20), L, 'floor + %d bubbles/s at %d dB' % (rate, rel))
    b = bubbles(rate=600, flo=800, fhi=12000); tag(fl + b * .5, L, 'floor + 600/s 0.8-12k at -6')
    b = bubbles(rate=600, xi=.4); tag(fl + b * .5, L, 'floor + 600/s rise .4 at -6')
    b = bubbles(rate=600, flo=300, fhi=3000); tag(fl + b * .5, L, 'floor + 600/s 0.3-3k at -6')
    b = bubbles(rate=600, dmul=.5); tag(fl + b * .5, L, 'floor + 600/s long ring at -6')
    b = bubbles(rate=600); tag(b, L, 'bubbles only 600/s'); tag(bubbles(rate=2400, pol=True), L, 'bubbles only 2400/s random sign')
    tag(floor(tilt=-2.) , L, 'floor darker (2 dB/oct)'); tag(floor(tilt=2.), L, 'floor brighter (2 dB/oct)')
