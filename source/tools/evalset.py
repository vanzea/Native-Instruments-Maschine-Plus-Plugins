#!/usr/bin/env python3
"""Renders every element of tools/elements.txt with a vw_solo binary and tags the results.
   python3 -I tools/evalset.py <vw_solo binary> <out dir> <model dir> [only-name-prefix]"""
import sys, os, subprocess, json
binary, outdir, model = sys.argv[1:4]; only = sys.argv[4] if len(sys.argv) > 4 else ''
os.makedirs(outdir, exist_ok=True)
here = os.path.dirname(os.path.abspath(__file__))
rows = []
for line in open(os.path.join(here, 'elements.txt')):
    if line.startswith('#') or not line.strip(): continue
    name, secs, settings, labels = [s.strip() for s in line.split('|')]
    if only and not name.startswith(only): continue
    labels = [l.strip() for l in labels.split(';')]
    wav = os.path.join(outdir, name + '.wav')
    r = subprocess.run([binary, wav, secs] + settings.split(), capture_output=True, text=True)
    stat = r.stderr.strip().split(wav)[-1].strip()
    rows.append((name, wav, labels, stat))
# one tagger process per element so that each prints its own labels
for name, wav, labels, stat in rows:
    r = subprocess.run([sys.executable, '-I', os.path.join(here, 'tagger.py'), model, name + '=' + wav, '--labels', ','.join(l.replace(',', '\x01') for l in labels), '--top', '5',
                        '--json', os.path.join(outdir, name + '.json')], capture_output=True, text=True)
    out = [l for l in r.stdout.split('\n') if l.strip()]
    print((out[0] if out else name + ' FAILED ' + r.stderr[-200:]).replace('\x01', ','), ' ##', stat)
