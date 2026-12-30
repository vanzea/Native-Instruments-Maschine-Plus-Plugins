#!/usr/bin/env python3
"""Quick try-out: renders variants with a vw_solo binary, tags them and prints labels, spectrum and level.
   python3 -I tools/tryit.py <binary> <seconds> [--labels "A;B"] [--top N] "name: key=value ..." ..."""
import sys, os, subprocess, tempfile
import numpy as np, soundfile as sf
from scipy.signal import resample_poly
import sherpa_onnx
MODEL = os.environ.get('VELDWERK_TAGGER', 'sherpa-onnx-ced-small-audio-tagging-2024-04-19')   # folder of the tagging model, see MEASURING.txt
BANDS = [63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000]
def norm(x):
    x = x * (10 ** (-23 / 20) / (float(np.sqrt(np.mean(x * x))) + 1e-9)); pk = float(np.abs(x).max())
    return (x * (0.98 / pk) if pk > 0.98 else x).astype(np.float32)
def spectrum(x, sr):
    n = 4096; w = np.hanning(n); fr = np.fft.rfftfreq(n, 1 / sr)
    S = np.array([np.abs(np.fft.rfft(x[i:i + n] * w)) ** 2 for i in range(0, len(x) - n, 2048)]); P = S.mean(axis=0); tot = P.sum() + 1e-20
    b = [10 * np.log10(P[(fr >= f / 1.414) & (fr < f * 1.414)].sum() / tot + 1e-12) for f in BANDS]
    fl = int(.05 * sr); lev = np.array([10 * np.log10(np.mean(x[i:i + fl] ** 2) + 1e-12) for i in range(0, len(x) - fl, fl)])
    X = np.fft.rfft(x); f2 = np.fft.rfftfreq(len(x), 1 / sr); X[(f2 < 2000) | (f2 > 8000)] = 0; h = np.fft.irfft(X, len(x))
    return b, float(np.percentile(lev, 90) - np.percentile(lev, 10)), float(np.mean(x ** 4) / (np.mean(x ** 2) ** 2 + 1e-20)), float(np.mean(h ** 4) / (np.mean(h ** 2) ** 2 + 1e-20))
def main():
    a = sys.argv[1:]; binary = a[0]; secs = a[1]; labels = []; top = 6; variants = []; i = 2; seeds = 1
    while i < len(a):
        if a[i] == '--labels': labels = [s.strip() for s in a[i + 1].split(';')]; i += 2
        elif a[i] == '--seeds': seeds = int(a[i + 1]); i += 2
        elif a[i] == '--top': top = int(a[i + 1]); i += 2
        else: variants.append(a[i]); i += 1
    cfg = sherpa_onnx.AudioTaggingConfig(model=sherpa_onnx.AudioTaggingModelConfig(ced=os.path.join(MODEL, 'model.onnx'), num_threads=2, debug=False, provider='cpu'),
                                         labels=os.path.join(MODEL, 'class_labels_indices.csv'), top_k=527)
    tagger = sherpa_onnx.AudioTagging(cfg); tmp = tempfile.mkdtemp(prefix='vwtry')
    print('%-16s %s | spread | kurt | rms' % ('', ' '.join('%4d' % b for b in BANDS)))
    for k, v in enumerate(variants):
        name, args = (v.split(':', 1) + [''])[:2] if ':' in v else ('v%d' % k, v)
        probs = []; names = [None] * 527; bs = []; sps = []; ks = []; khs = []; rmss = []; pks = []; cpus = []
        for seed in range(1, seeds + 1):
            wav = os.path.join(tmp, 'v%d.wav' % k)
            r = subprocess.run([binary, wav, secs] + args.split() + (['seed=%d' % seed] if seeds > 1 else []), capture_output=True, text=True)
            x, sr = sf.read(wav, dtype='float32', always_2d=True); x = x.mean(axis=1); x = x[int(1.5 * sr):]   # skip the fade-in
            b, spread, kurt, kh = spectrum(x, sr); bs.append(b); sps.append(spread); ks.append(kurt); khs.append(kh)
            try:
                t = r.stderr.split('rms')[-1].split(); rmss.append(float(t[0])); pks.append(float(t[3])); cpus.append(float(t[6]))
            except Exception: pass
            from math import gcd
            g = gcd(16000, sr); y = resample_poly(x, 16000 // g, sr // g).astype(np.float32)
            for p in ([y[j:j + 160000] for j in range(0, max(1, len(y) - 80000), 160000)] if len(y) > 160000 else [y]):
                if len(p) < 16000: continue
                st = tagger.create_stream(); st.accept_waveform(16000, norm(p)); vv = np.zeros(527, dtype=np.float32)
                for e in tagger.compute(st, top_k=527): vv[e.index] = e.prob; names[e.index] = e.name
                probs.append(vv)
        m = np.stack(probs).mean(axis=0); idx = {n: q for q, n in enumerate(names) if n}; order = np.argsort(m)[::-1][:top]
        b = np.mean(np.array(bs), axis=0); spread = float(np.mean(sps)); kurt = float(np.median(ks)); kh = float(np.median(khs))
        stat = ('%.1f dB peak %.1f dB cpu %.2f %%' % (np.mean(rmss), np.max(pks), np.mean(cpus))) if rmss else r.stderr.strip()[-80:]
        print('%-16s %s | %4.1f | %4.1f/%5.1f | %s' % (name.strip()[:16], ' '.join('%4.0f' % q for q in b), spread, kurt, kh, stat.replace('  ', ' ')))
        print('%-16s %s  ||  %s' % ('', ' | '.join('%s %.2f' % (l, m[idx[l]]) if l in idx else l + ' ?' for l in labels), ', '.join('%s %.2f' % (names[q], m[q]) for q in order)))
main()
