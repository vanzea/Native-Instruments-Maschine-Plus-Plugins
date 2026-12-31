# Compares two outputs of test_sound: the largest difference per setting, in dB below the loudest sample.
import sys, numpy as np
N = 48000 * 3; a, b = (np.fromfile(x, np.float32).reshape(-1, 2 * N) for x in sys.argv[1:3]); names = open(sys.argv[3]).read().split('\n')
d = [(20 * np.log10(max(1e-12, np.abs(x - y).max()) / max(1e-9, np.abs(x).max())), 20 * np.log10(max(1e-12, np.sqrt(((x - y) ** 2).mean())) / max(1e-9, np.sqrt((x ** 2).mean()))), n, i) for i, (x, y, n) in enumerate(zip(a, b, names))]
d.sort(reverse=True); print(len(d), 'settings; bad samples', np.count_nonzero(~np.isfinite(b)), '; median %.0f dB' % np.median([x[0] for x in d]))
print('identical length', a.shape == b.shape, '; above -80 dB:', sum(x[0] > -80 for x in d))
for x in d[:8]: print('  peak %.1f dB  rms %.1f dB  %s (#%d)' % x)
