#!/usr/bin/env python3
"""Prints, per group of audio files, the median octave-band spectrum (dB relative to the file's total power),
the spread of the level over time and how impulsive the sound is.
   python3 -I tools/spectrum.py <group>=<glob> ..."""
import sys, glob
import numpy as np, soundfile as sf
BANDS = [63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000]
def analyse(path):
    x, sr = sf.read(path, dtype='float32', always_2d=True); x = x.mean(axis=1)
    nz = np.where(np.abs(x) > 1e-4)[0]
    if len(nz) < sr // 2: return None
    x = x[nz[0]:nz[-1] + 1]                       # ESC-50 pads short clips with silence
    n = 4096; hop = 2048; w = np.hanning(n)
    if len(x) < n * 2: return None
    fr = np.fft.rfftfreq(n, 1 / sr)
    S = np.array([np.abs(np.fft.rfft(x[i:i + n] * w)) ** 2 for i in range(0, len(x) - n, hop)])
    P = S.mean(axis=0); tot = P.sum() + 1e-20
    bands = [10 * np.log10(P[(fr >= f / 1.414) & (fr < f * 1.414)].sum() / tot + 1e-12) for f in BANDS]
    fl = int(0.05 * sr); lev = np.array([10 * np.log10(np.mean(x[i:i + fl] ** 2) + 1e-12) for i in range(0, len(x) - fl, fl)])
    kurt = float(np.mean(x ** 4) / (np.mean(x ** 2) ** 2 + 1e-20))
    # high band (2-8 kHz) impulsiveness: kurtosis of the band-passed signal
    X = np.fft.rfft(x); f2 = np.fft.rfftfreq(len(x), 1 / sr); X[(f2 < 2000) | (f2 > 8000)] = 0; h = np.fft.irfft(X, len(x))
    kh = float(np.mean(h ** 4) / (np.mean(h ** 2) ** 2 + 1e-20))
    return bands, float(np.percentile(lev, 90) - np.percentile(lev, 10)), kurt, kh
print('%-20s %s | level spread 10-90%% | kurtosis all / 2-8 kHz' % ('', ' '.join('%5d' % b for b in BANDS)))
for a in sys.argv[1:]:
    name, pat = a.split('=', 1); rows = [r for r in (analyse(f) for f in sorted(glob.glob(pat))) if r]
    if not rows: print(name, '(nothing)'); continue
    B = np.median(np.array([r[0] for r in rows]), axis=0)
    print('%-20s %s | %5.1f dB | %5.1f / %5.1f   (n=%d)' % (name, ' '.join('%5.0f' % b for b in B), np.median([r[1] for r in rows]), np.median([r[2] for r in rows]), np.median([r[3] for r in rows]), len(rows)))
