// Tests for the Dreun engine.
//   test_dreun compare <folder> <sample rate>   compares with the page's kicks (tools/dreun_reference.js)
//   test_dreun play                             presets, choke, groove timing, random soak, processor load
#include "dreun_engine.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>
using namespace dreun;
static int bad = 0;
static void check (bool ok, const char* what) { printf ("  %s  %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad++; }

static int compare (const std::string& dir, double sr) {
    std::ifstream pf (dir + "/params.txt"); std::string key; double lo, hi, def, skew; int nopt, i = 0; bool same = true;
    while (pf >> key >> lo >> hi >> def >> skew >> nopt) {
        int id = -1; for (int k = 0; k < kNumSound; k++) if (key == kDefs[k].key) id = k;
        if (id != i || kDefs[id].min != lo || kDefs[id].max != hi || kDefs[id].def != def || kDefs[id].skew != skew || kDefs[id].nOpt != nopt) { printf ("table differs at %s (position %d, found %d)\n", key.c_str (), i, id); same = false; }
        i++;
    }
    check (same && i == kNumSound, "parameter table equals the page's (names, ranges, defaults, skews)");
    std::ifstream cf (dir + "/cases.txt"); int np, nc; cf >> np >> nc; FILE* rf = fopen ((dir + "/ref.f32").c_str (), "rb");
    auto v = std::make_unique<Voice> (); double worst = 0; int lenBad = 0, over = 0, presetBad = 0; std::string worstName;
    for (int c = 0; c < nc; c++) {
        std::string name; int len, note; double vel, P[kNumSound]; cf >> name >> len >> vel >> note; for (int k = 0; k < np; k++) cf >> P[k];
        if (c < kNumPresets) { double Q[kNumSound]; loadPreset (c, Q); for (int k = 0; k < np; k++) if (Q[k] != P[k]) presetBad++; }
        std::vector<float> ref (len); if (fread (ref.data (), 4, len, rf) != (size_t)len) { printf ("short file\n"); return 1; }
        v->start (P, vel, note, sr); if (v->length () != len) { lenBad++; continue; }
        std::vector<double> y (len + 64, 0.0); for (int p = 0; p < len; p += 256) v->render (y.data () + p, std::min (256, len + 1 - p));
        double e = 0, s = 1e-30; for (int k = 0; k < len; k++) { e += (y[k] - ref[k]) * (y[k] - ref[k]); s += (double)ref[k] * ref[k]; }
        const double db = 10 * std::log10 (e / s + 1e-30); if (c == 0 || db > worst) { worst = db; worstName = name; } if (db > -80) { over++; printf ("  %s: %.1f dB\n", name.c_str (), db); }
    }
    fclose (rf); printf ("  %d kicks; largest difference %.1f dB relative to the kick (%s)\n", nc, worst, worstName.c_str ());
    check (presetBad == 0, "presets equal the page's"); check (lenBad == 0, "lengths equal"); check (over == 0, "every kick within -80 dB of the page's");
    return bad;
}

static int play () {
    auto E = std::make_unique<Engine> (); const double sr = 48000; float l[512], r[512]; char text[200];
    for (int k = 0; k < kNumPresets; k++) {   // level of each preset, and that it ends in silence
        E->setSampleRate (sr); E->reset (); loadPreset (k, E->p); E->noteOn (60, 1, 0); double pk = 0, last = 0; int len = 0;
        for (int b = 0; b < 48000 * 5 / 512; b++) { if (E->process (l, r, 512, false, 0, 120)) len = b; last = 0; for (float x : l) { pk = std::max (pk, (double)std::fabs (x)); last = std::max (last, (double)std::fabs (x)); } }
        snprintf (text, 200, "%-13s peak %5.1f dBFS, %.2f s, then silence", kPresets[k].name, 20 * std::log10 (pk), len * 512 / sr); check (last == 0 && pk > .1 && pk <= .8913, text);
    }
    // groove: one hit per beat, exactly on it, for several block sizes, with a loop of 4 beats
    for (int bs : {17, 64, 256, 512}) for (double bpm : {126.0, 93.7}) {
        E->reset (); loadPreset (0, E->p); E->p[osc1_decay] = 20; E->groove = true; const double inc = bpm / 60 / sr; double ppq = 0; int hits = 0, late = 0; long pos = 0; double prev = 0; long quiet = 1 << 20; double lastBeat = -1;
        while (pos < sr * 30) {
            E->process (l, r, bs, true, ppq, bpm);
            for (int k = 0; k < bs; k++) { const double a = std::fabs (l[k]); if (a > .02 && quiet > 2000) { hits++; const double at = ppq + k * inc, d = std::fabs (at - std::round (at)) / inc; if (d > 4) late++; lastBeat = at; } quiet = a > .001 ? 0 : quiet + 1; prev = a; }
            ppq += bs * inc; pos += bs; if (ppq >= 4) ppq -= 4;
        }
        (void)prev; (void)lastBeat; const int want = (int)std::ceil (pos * inc - 1e-9); snprintf (text, 200, "groove, block %d, %.1f BPM: %d hits, %d expected, %d off the beat", bs, bpm, hits, want, late); check (std::abs (hits - want) <= 1 && late == 0, text);
    }
    E->reset (); { bool any = false; for (int b = 0; b < 100; b++) any |= E->process (l, r, 512, false, 0, 120); check (!any, "groove is silent while the host is stopped"); }
    E->groove = false;
    // soak: random knobs, notes, block sizes and sample rates
    { uint32_t s = 7; auto rnd = [&] { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0; }; long nBad = 0; double pk = 0; int most = 0; double secs = 0;
      for (double rate : {22050.0, 44100.0, 48000.0, 96000.0, 192000.0}) { E->setSampleRate (rate); E->reset (); long pos = 0; const long end = (long)(rate * 300);
        while (pos < end) { for (int k = 0; k < 3; k++) if (rnd () < .15) { const int id = (int)(rnd () * kNumSound); E->p[id] = toPlain (kDefs[id], rnd ()); }
          if (rnd () < .002) loadPreset ((int)(rnd () * kNumPresets), E->p);
          if (rnd () < .001) E->groove = !E->groove; E->velVar = rnd () < .5 ? 0 : 80 * rnd ();
          const int n = 1 + (int)(rnd () * 512); if (rnd () < .05) E->noteOn (24 + (int)(rnd () * 73), rnd (), (int)(rnd () * n)); if (rnd () < .003) for (int k = 0; k < 20; k++) E->noteOn (60, 1, (int)(rnd () * n));
          E->process (l, r, n, true, pos / rate * 2, 120); most = std::max (most, E->activeVoices ()); for (int k = 0; k < n; k++) { if (!std::isfinite (l[k])) nBad++; pk = std::max (pk, (double)std::fabs (l[k])); } pos += n; }
        secs += 300; }
      snprintf (text, 200, "soak %.0f min at 22-192 kHz: %ld bad samples, peak %.3f, at most %d hits overlapping", secs / 60, nBad, pk, most); check (nBad == 0 && pk <= .8913, text); }
    // processor load: a kick on every beat at 126 BPM
    E->setSampleRate (sr); E->velVar = 0;
    for (int k = -1; k < kNumPresets; k++) { double best = 1e9; for (int run = 0; run < 5; run++) { E->reset (); E->groove = true; loadPreset (std::max (k, 0), E->p);
        if (k < 0) { for (int id : {tx_saw, tx_fold, tx_square, tx_triangle, tx_selffm, tx_sync, kn_depth, osc2_level, n2_level, sh_level, sat_drive, sw_bounce, sh_pitchenv}) E->p[id] = 50; E->p[tex2] = 1; E->p[fe_depth] = 2; E->p[eq1_g] = E->p[eq2_g] = 6; E->p[hpf_f] = 30; E->p[hpf_slope] = E->p[lpf_slope] = 3; E->p[osc1_decay] = 1250; E->p[sw_drift] = 3; E->p[n1_filter] = E->p[n2_filter] = 1; E->p[n1_slope] = 48; }
        const auto t0 = std::chrono::steady_clock::now (); for (int b = 0; b < 48000 * 10 / 256; b++) E->process (l, r, 256, true, b * 256 / sr * 2.1, 126); best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now () - t0).count ()); }
      printf ("  load %-13s %.2f %% of one core\n", k < 0 ? "(everything on)" : kPresets[k].name, best * 10); }
    return bad;
}
int main (int argc, char** argv) {
    if (argc == 4 && std::string (argv[1]) == "compare") return compare (argv[2], atof (argv[3]));
    if (argc == 2 && std::string (argv[1]) == "play") return play ();
    printf ("usage: test_dreun compare <folder> <sample rate> | play\n"); return 1;
}
