// Tests for the Rondzing engine.
//   test_rondzing compare <folder> <sample rate>   against the page (tools/rondzing_reference.js)
//   test_rondzing play                             added controls, random soak, processor load
#include "rondzing_engine.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <string>
using namespace rondzing;
static int bad = 0; static void check (bool ok, const std::string& s) { printf ("  %s  %s\n", ok ? "ok  " : "FAIL", s.c_str ()); if (!ok) bad++; }
static std::string fmt (const char* f, double a = 0, double b = 0, double c = 0) { char t[250]; snprintf (t, 250, f, a, b, c); return t; }
static int compare (const std::string& dir, double sr) {
    { std::ifstream f (dir + "/params.txt"); std::string k; double lo, hi, def, step, skew; int i = 0; bool same = true; while (f >> k >> lo >> hi >> def >> step >> skew) { const Def& d = kDefs[i++]; if (k != d.key || lo != d.lo || hi != d.hi || def != d.def || step != d.step || skew != d.skew) { same = false; printf ("  differs: %s\n", k.c_str ()); } } check (same && i == kNumParams, "parameter table equals the page's"); }
    std::ifstream f (dir + "/cases.txt"); int nc; f >> nc; FILE* r = fopen ((dir + "/ref.f32").c_str (), "rb"); double worst = -999; int over = 0, pre = 0, same = 0; std::string wn; std::vector<float> y (1100 * 256), z (1100 * 256);
    for (int c = 0; c < nc; c++) {
        auto e = std::make_unique<Engine> (); std::string name; f >> name >> e->rubSpeed >> e->wheel; e->rubGrip = .7; e->sleep = false; for (double& x : e->p) f >> x; e->setSampleRate (sr);
        if (c < kNumPresets) for (int i = 0; i < kNumParams; i++) { if (kPresets[c].v[i] != e->p[i]) pre++; if (std::fabs (toPlain (i, toNorm (i, e->p[i])) - e->p[i]) > 1e-9) pre++; }
        if (fread (y.data (), 4, y.size (), r) != y.size ()) return 1;
        float L[128], R[128];
        for (int b = 0; b < 1100; b++) {
            auto on = [&] (int n, double v) { e->noteOn (n, v, 0); }; auto off = [&] (int n) { e->noteOff (n, 0); };
            switch (b) { case 0: on (48, .8); break; case 60: off (48); break; case 90: on (55, .5); on (43, 1); break; case 200: e->bend = 1.3; off (55); break; case 260: e->setPedal (true); off (43); on (36, .9); break; case 300: off (36); break; case 380: e->setPedal (false); e->bend = 0; break;
                case 420: for (int n : {60, 64, 67, 70, 72}) on (n, .7); break; case 500: for (int n : {60, 64, 67, 70, 72}) off (n); break; case 900: e->kill (); break; case 940: on (50, 1); break; case 1000: off (50); break; }
            e->process (L, R, 128); for (int i = 0; i < 128; i++) { z[b * 256 + 2 * i] = L[i]; z[b * 256 + 2 * i + 1] = R[i]; }
        }
        long first = -1; for (size_t i = 0; i < y.size () && first < 0; i++) if (y[i] != z[i]) first = (long)i; if (first < 0) same++; else if (getenv ("FIRST")) printf ("@ %s block %ld sample %ld rub %.2f wheel %.2f mode %g track %g mono %g organic %g filter %g ring %g size %g y %g z %g\n", name.c_str (), first / 256, first % 256 / 2, e->rubSpeed, e->wheel, e->p[mode], e->p[track], e->p[mono], e->p[organic], e->p[filter], e->p[ring], e->p[size], y[first], z[first]); double er = 0, s = 1e-20; for (size_t i = 0; i < y.size (); i++) { er += ((double)y[i] - z[i]) * ((double)y[i] - z[i]); s += (double)y[i] * y[i]; } const double d = 10 * std::log10 (er / s + 1e-20);
        if (d > worst) { worst = d; wn = name; } if (d > -80) { over++; printf ("  %s: %.0f dB (mode %g)\n", name.c_str (), d, e->p[mode]); }
    }
    fclose (r); check (pre == 0, "presets equal the page's"); printf ("  %d of %d settings equal in every bit; largest difference %.0f dB, %d above -80 dB\n", same, nc, worst, over); check (same == nc || over == 0, "the port gives the page's sound"); return bad;
}
static int play () {
    float L[512], R[512]; const double sr = 48000; auto level = [&] (Engine& e, double sec) { double s = 0; long n = 0; for (long k = 0; k < sec * sr; k += 256) { e.process (L, R, 256); for (int i = 0; i < 256; i++) s += L[i] * L[i]; n += 256; } return 10 * std::log10 (s / n + 1e-14); };
    for (int k = 0; k < kNumPresets; k++) { Engine e; std::copy (kPresets[k].v, kPresets[k].v + kNumParams, e.p); e.noteOn (48, 1, 0); const double a = level (e, .5); e.noteOff (48, 0); const double b = level (e, 1); level (e, 12); const double c = level (e, 1); printf ("  %-13s held %.0f dB, released %.0f dB, 13 s later %.0f dB, voices %d\n", kPresets[k].name, a, b, c, e.active ()); }
    { double r[3]; for (int m = 0; m < 3; m++) { Engine e; std::copy (kPresets[4].v, kPresets[4].v + kNumParams, e.p); e.linger = m != 1; e.noteOn (48, 1, 0); level (e, .5); e.noteOff (48, 0); if (m == 2) e.stopLinger (); level (e, 5); r[m] = level (e, 1); } check (r[0] > -50 && r[1] < -90 && r[2] < -90, fmt ("scrape 5 s after the note: Linger on %.0f dB, off %.0f dB, on but host stopped %.0f dB", r[0], r[1], r[2])); }
    { Engine e; e.p[mode] = 1; e.noteOn (48, 1, 0); level (e, 1); e.kill (); level (e, .1); check (level (e, 1) < -130 && e.active () == 0, "Kill empties everything"); }
    uint32_t r = 3; auto rnd = [&] { r = r * 1664525u + 1013904223u; return (r >> 8) / 16777216.0; }; long nan = 0; double pk = 0;
    for (double rate : {22050., 44100., 48000., 96000., 192000.}) { auto e = std::make_unique<Engine> (); e->setSampleRate (rate); for (long k = 0; k < rate * 90;) { for (int i = 0; i < kNumParams; i++) if (rnd () < .004) e->p[i] = toPlain (i, rnd ()); if (rnd () < .04) e->noteOn ((int)(rnd () * 128), rnd (), (int)(rnd () * 300)); if (rnd () < .04) e->noteOff ((int)(rnd () * 128), 0); if (rnd () < .01) { e->wheel = rnd (); e->bend = rnd () * 4 - 2; e->rubSpeed = rnd () < .5 ? 0 : rnd (); e->rubGrip = rnd (); e->linger = rnd () < .5; e->setPedal (rnd () < .3); } if (rnd () < .001) e->kill (); const int n = 1 + (int)(rnd () * 512); e->process (L, R, n); for (int i = 0; i < n; i++) { if (!std::isfinite (L[i]) || !std::isfinite (R[i])) nan++; pk = std::max (pk, (double)std::max (std::fabs (L[i]), std::fabs (R[i]))); } k += n; } }
    check (!nan && pk < .95, fmt ("soak 7.5 minutes at 22 to 192 kHz: %.0f bad samples, peak %.3f", nan, pk));
    for (int m = 0; m < 4; m++) for (int nv : {1, 8}) { double best = 9; for (int k = 0; k < 3; k++) { Engine e; e.p[mode] = m; e.p[mono] = 0; e.p[ring] = 6; for (int i = 0; i < nv; i++) e.noteOn (40 + 3 * i, 1, 0); const auto t = std::chrono::steady_clock::now (); level (e, 4); best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now () - t).count () / 4); } printf ("  load, exciter %d, %d voice(s): %.1f %% of one core\n", m, nv, best * 100); }
    return bad;
}
int main (int argc, char** argv) { if (argc == 4 && std::string (argv[1]) == "compare") return compare (argv[2], atof (argv[3])); if (argc == 2) return play (); return 1; }
