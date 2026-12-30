#!/usr/bin/env python3
"""Tags audio files with a pretrained AudioSet model (CED, through sherpa-onnx) and prints, per group of
files, the mean probability of chosen labels and the strongest labels overall.

  python3 -I tools/tagger.py <model_dir> <group>=<glob> [<group>=<glob> ...] [--labels "Rain,Wind"] [--top 6] [--json out.json]

Every file is mixed to mono, resampled to 16 kHz, brought to the same loudness (-23 dB RMS, peaks limited)
and cut into 10 s pieces (shorter files are used whole)."""
import sys, glob, json, os, hashlib
import numpy as np, soundfile as sf
from scipy.signal import resample_poly
import sherpa_onnx

def load(path):
    x, sr = sf.read(path, dtype='float32', always_2d=True)
    x = x.mean(axis=1)
    if sr != 16000:
        from math import gcd
        g = gcd(16000, sr); x = resample_poly(x, 16000 // g, sr // g).astype(np.float32)
    return x

def normalise(x):
    rms = float(np.sqrt(np.mean(x * x)) + 1e-9)
    x = x * (10 ** (-23 / 20) / rms)
    pk = float(np.abs(x).max())
    if pk > 0.98: x = x * (0.98 / pk)
    return x.astype(np.float32)

def main():
    args = sys.argv[1:]
    model_dir = args[0]; groups = []; labels = []; top = 6; out_json = None
    i = 1
    while i < len(args):
        a = args[i]
        if a == '--labels': labels = [s.strip().replace('\x01', ',') for s in args[i + 1].split(',')]; i += 2
        elif a == '--top': top = int(args[i + 1]); i += 2
        elif a == '--json': out_json = args[i + 1]; i += 2
        else: name, pat = a.split('=', 1); groups.append((name, sorted(glob.glob(pat)))); i += 1
    cfg = sherpa_onnx.AudioTaggingConfig(
        model=sherpa_onnx.AudioTaggingModelConfig(ced=os.path.join(model_dir, 'model.onnx'), num_threads=2, debug=False, provider='cpu'),
        labels=os.path.join(model_dir, 'class_labels_indices.csv'), top_k=527)
    tagger = sherpa_onnx.AudioTagging(cfg)
    names = None; result = {}
    for gname, files in groups:
        probs = []
        for f in files:
            x = load(f)
            pieces = [x[k:k + 160000] for k in range(0, max(1, len(x) - 80000), 160000)] if len(x) > 160000 else [x]
            for p in pieces:
                if len(p) < 16000: continue
                s = tagger.create_stream(); s.accept_waveform(16000, normalise(p))
                ev = tagger.compute(s, top_k=527)
                v = np.zeros(527, dtype=np.float32)
                if names is None: names = [None] * 527
                for e in ev: v[e.index] = e.prob; names[e.index] = e.name
                probs.append(v)
        if not probs: print('%-22s (no audio)' % gname); continue
        P = np.stack(probs); m = P.mean(axis=0)
        order = np.argsort(m)[::-1][:top]
        line = '%-22s n=%-3d ' % (gname, len(P))
        if labels:
            idx = {n: k for k, n in enumerate(names) if n}
            line += ' | '.join('%s %.2f' % (l, m[idx[l]]) if l in idx else '%s ?' % l for l in labels) + '  ||  '
        line += ', '.join('%s %.2f' % (names[k], m[k]) for k in order)
        print(line)
        result[gname] = {names[k]: float(m[k]) for k in range(527) if names[k]}
    if out_json: json.dump(result, open(out_json, 'w'))

main()
