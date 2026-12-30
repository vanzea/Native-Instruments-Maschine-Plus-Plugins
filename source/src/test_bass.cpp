// Lood Bass knob: share of energy below 60 / 120 Hz and peak level at several settings.
#include "lood_engine.h"
#include <cstdio>
#include <vector>
#include <cmath>
using namespace lood;
int main () {
    const int sr = 44100, block = 256; const double tempo = 78.0, pps = tempo / (60.0 * sr);
    for (float bass : {1.0f, 0.75f, 0.5f, 0.25f, 0.0f}) {
        Engine e; e.setSampleRate (sr); e.m.bass = bass;
        float bl[block], br[block]; double ppq = 0; std::vector<float> x; float peak = 0; bool nan = false;
        while (ppq < 64.0) { e.process (bl, br, block, true, ppq, tempo); for (int i = 0; i < block; i++) { x.push_back (bl[i]); peak = std::max (peak, std::fabs (bl[i])); if (bl[i] != bl[i]) nan = true; } ppq += block * pps; }
        // 4th-order low-pass energy split (two cascaded SVFs) at 60 and 120 Hz
        double tot = 0, e60 = 0, e120 = 0; SVF a, b, c, d; a.set (60, 0.707f, sr); b.set (60, 0.707f, sr); c.set (120, 0.707f, sr); d.set (120, 0.707f, sr);
        for (float v : x) { float lp, bp, hp, lp2; a.tick (v, lp, bp, hp); b.tick (lp, lp2, bp, hp); e60 += lp2 * lp2; c.tick (v, lp, bp, hp); d.tick (lp, lp2, bp, hp); e120 += lp2 * lp2; tot += v * v; }
        printf ("bass %3.0f%%: peak %.3f  rms %.4f  energy <60 Hz %4.1f%%  <120 Hz %4.1f%%  level <60 Hz %+.1f dB %s\n", bass * 100, peak, std::sqrt (tot / x.size ()), 100 * e60 / tot, 100 * e120 / tot, 10 * std::log10 (e60 / x.size () + 1e-12), nan ? "NAN" : "");
    }
    return 0;
}
