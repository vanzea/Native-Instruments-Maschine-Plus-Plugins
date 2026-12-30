#!/usr/bin/env python3
"""Spectrogram sheets: pairs of (real recording, Veldwerk) for visual comparison.
   python3 -I tools/specgram.py out.png "title|file|start|seconds" ..."""
import sys
import numpy as np, soundfile as sf
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
from scipy.signal import spectrogram
items = [a.split('|') for a in sys.argv[2:]]
n = len(items); cols = 2; rows = (n + 1) // 2
fig, axs = plt.subplots(rows, cols, figsize=(15, 2.6 * rows), squeeze=False)
for k, (title, path, t0, secs) in enumerate(items):
    ax = axs[k // cols][k % cols]
    x, sr = sf.read(path, dtype='float32', always_2d=True); x = x.mean(axis=1)[int(float(t0) * sr):int((float(t0) + float(secs)) * sr)]
    f, t, S = spectrogram(x, sr, nperseg=2048, noverlap=1536, window='hann')
    S = 10 * np.log10(S + 1e-14); top = np.percentile(S[(f > 80) & (f < 12000)], 99.5)
    m = (f >= 50) & (f <= min(16000, sr / 2))
    ax.pcolormesh(t, f[m], S[m], vmin=top - 65, vmax=top, cmap='magma', shading='auto', rasterized=True)
    ax.set_yscale('log'); ax.set_ylim(50, 16000); ax.set_yticks([100, 1000, 10000]); ax.set_yticklabels(['100', '1k', '10k']); ax.set_title(title, fontsize=10, loc='left')
for k in range(n, rows * cols): axs[k // cols][k % cols].axis('off')
plt.tight_layout(); plt.savefig(sys.argv[1], dpi=70)
