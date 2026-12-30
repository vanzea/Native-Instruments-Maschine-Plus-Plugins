#!/usr/bin/env python3
"""A sheet of spectrograms in three columns: the real recording, Veldwerk 1.3, Veldwerk 2.0.
   python3 -I tools/compare_sheet.py out.png "row title|real file|start|v1.3 file|start|v2 file|start|seconds" ..."""
import sys
import numpy as np, soundfile as sf
import matplotlib; matplotlib.use('Agg')
import matplotlib.pyplot as plt
from scipy.signal import spectrogram
rows = [a.split('|') for a in sys.argv[2:]]
fig, axs = plt.subplots(len(rows), 3, figsize=(15, 2.35 * len(rows)), squeeze=False)
for i, (title, f0, t0, f1, t1, f2, t2, secs) in enumerate(rows):
    for j, (path, st, head) in enumerate(((f0, t0, 'a real recording'), (f1, t1, 'Veldwerk 1.3'), (f2, t2, 'Veldwerk 2.0'))):
        ax = axs[i][j]
        x, sr = sf.read(path, dtype='float32', always_2d=True); x = x.mean(axis=1)[int(float(st) * sr):int((float(st) + float(secs)) * sr)]
        f, t, S = spectrogram(x, sr, nperseg=2048, noverlap=1536, window='hann')
        S = 10 * np.log10(S + 1e-14); top = np.percentile(S[(f > 80) & (f < 12000)], 99.5)
        m = (f >= 50) & (f <= min(16000, sr / 2))
        ax.pcolormesh(t, f[m], S[m], vmin=top - 65, vmax=top, cmap='magma', shading='auto', rasterized=True)
        ax.set_yscale('log'); ax.set_ylim(50, 16000); ax.set_yticks([100, 1000, 10000]); ax.set_yticklabels(['100 Hz', '1 kHz', '10 kHz'], fontsize=8)
        ax.tick_params(axis='x', labelsize=8); ax.set_title('%s: %s' % (title, head), fontsize=10, loc='left')
        if i == len(rows) - 1: ax.set_xlabel('seconds', fontsize=8)
plt.tight_layout(); plt.savefig(sys.argv[1], dpi=80)
