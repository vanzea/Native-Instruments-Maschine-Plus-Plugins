// Tests for the Huiver engine.
//   test_huiver compare <reference program>   bit-for-bit comparison with the original Audrey II code
//   test_huiver play                          notes, gate, run, drift, random soak, processor load
//   test_huiver tune                          where the drone starts, and how fast it builds
//   test_huiver wav <out.f32> <seconds> [name=value ...]   render with knob positions 0..1
//
// Building the reference (AUDREY = a clone of the repository with its DaisySP submodule): copy
// Source/*.h, BiquadFilters.cpp, FeedbackSynthEngine.cpp and KarplusString.cpp to a folder S, remove
// FeedbackSynthControls.h, replace std::tanf by std::tan in DSPUtils.h, put a memory/sdram_alloc.h in a
// folder H in which SDRAM::allocate<T>() returns new T, zero-filled, and compile with
//   g++ -O2 -std=c++17 -fpermissive -IS -IH -IAUDREY/lib/DaisySP/Source -IAUDREY/lib/DaisySP/Source/Utility
//       reference_audrey.cpp S/*.cpp $(find AUDREY/lib/DaisySP/Source -name '*.cpp')
#include "huiver_engine.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
using namespace huiver;
static int bad = 0;
static void check (bool ok, const std::string& s) { printf ("  %s  %s\n", ok ? "ok  " : "FAIL", s.c_str ()); if (!ok) bad++; }
static std::string fmt (const char* f, double a = 0, double b = 0, double c = 0, double d = 0) { char t[300]; snprintf (t, 300, f, a, b, c, d); return t; }
static double db (double x) { return 20 * std::log10 (x + 1e-12); }
static uint32_t rs = 99; static double rnd () { rs = rs * 1664525u + 1013904223u; return (rs >> 8) / 16777216.0; }
struct Run { std::unique_ptr<Engine> e = std::make_unique<Engine> (); float l[512], r[512]; double sr;
    explicit Run (double s = 48000) : sr (s) { e->setSampleRate ((float)s); e->reset (); }
    double level (double sec, bool playing = true) { double s = 0; long n = 0; for (long k = 0; k < sec * sr; k += 256) { e->process (l, r, 256, playing); for (int i = 0; i < 256; i++) s += l[i] * l[i] + r[i] * r[i]; n += 512; } return std::sqrt (s / n); }
    // strongest pitch between 30 and 1000 Hz, by autocorrelation
    double pitch () { std::vector<float> x; for (int b = 0; b < 64; b++) { e->process (l, r, 256, true); x.insert (x.end (), l, l + 256); } double best = 0; int at = 0; const int lo = (int)(sr / 1000), hi = (int)(sr / 30); std::vector<double> c (hi + 1);
        for (int t = lo; t <= hi; t++) { double a = 0, e1 = 0, e2 = 0; for (int i = 0; i < 12000; i++) { a += x[i] * x[i + t]; e1 += x[i] * x[i]; e2 += x[i + t] * x[i + t]; } c[t] = a / std::sqrt (e1 * e2 + 1e-20); best = std::max (best, c[t]); }
        for (int t = lo + 1; t < hi; t++) if (c[t] > .9 * best && c[t] >= c[t - 1] && c[t] >= c[t + 1]) { at = t; break; }
        return at ? sr / at : 0; } };

static int compare (const char* ref) {
    int exact = 0; const int cases = 40; const double sec = 12; long first = -1;
    for (int c = 0; c < cases; c++) {
        float k[kNumKnobs]; for (float& x : k) x = (float)((int)(rnd () * 1000)) / 1000; if (c % 2 == 0) k[kFeedback] = .8f + .2f * k[kFeedback]; if (c < 30 && k[kVolume] < .4f) k[kVolume] = .7f; const bool sw = rnd () < .5;
        std::string cmd = std::string (ref) + " /tmp/huiver_ref.f32 " + std::to_string (sec); for (float x : k) cmd += fmt (" %.9g", x); cmd += sw ? " 1" : " 0"; if (system (cmd.c_str ())) return 1;
        FILE* f = fopen ("/tmp/huiver_ref.f32", "rb"); const long n = (long)(sec * 12000) * 4; std::vector<float> y (n * 2); if (fread (y.data (), 4, n * 2, f) != (size_t)n * 2) return 1; fclose (f);
        auto e = std::make_unique<Engine> (); e->setSampleRate (48000); e->noteMode = NOTES_PITCH; e->echoHalf = sw; memcpy (e->knob, k, sizeof k); e->reset (); long diff = -1; double pk = 0; float l[512], r[512];
        for (long p = 0; p < n;) { if (p == n / 2) for (int i = 0; i < kNumKnobs; i++) e->knob[i] = 1 - .5f * k[i]; int m = 1 + (int)(rnd () * 511); if (p < n / 2) m = (int)std::min<long> (m, n / 2 - p); m = (int)std::min<long> (m, n - p); e->process (l, r, m, false);
            for (int i = 0; i < m; i++) { pk = std::max (pk, (double)fabsf (y[2 * (p + i)])); if (diff < 0 && (l[i] != y[2 * (p + i)] || r[i] != y[2 * (p + i) + 1])) diff = p + i; } p += m; }
        if (diff < 0) exact++; else { printf ("  case %d differs from sample %ld (peak %.3f)\n", c, diff, pk); first = diff; }
        if (c < 6) printf ("  case %d: peak %.1f dBFS\n", c, db (pk));
    }
    (void)first; check (exact == cases, fmt ("%.0f of %.0f random settings identical to the original, every bit, %.0f s each with all knobs turned halfway", exact, cases, sec)); return bad;
}
static int tune () {
    for (float body : {.1f, .3f, .6f}) for (float note : {28.f, 40.f, 52.f}) { printf ("  body %.1f note %.0f:", body, note); for (float g : {.70f, .75f, .8f, .85f, .9f, 1.f}) { Run x; x.e->knob[kBody] = body; x.e->knob[kPitch] = (note - 16) / 56; x.e->knob[kFeedback] = g; double a[4]; for (double& v : a) v = db (x.level (2)); printf ("  fb%+.0f dB %.0f %.0f %.0f %.0f |", -60 + 72 * g, a[0], a[1], a[2], a[3]); } printf ("\n"); }
    return 0;
}
static int play () {
    { Run x; const double a = db (x.level (4)), b = db (x.level (4)); check (b > -40 && b < -6, fmt ("default settings: %.1f dB in the first 4 s, then %.1f dB", a, b)); }
    { Run x; x.e->noteMode = NOTES_GATE; x.e->knob[kEchoSend] = 0; const double q = db (x.level (4)); x.e->noteOn (45, 1, 100); const double a = db (x.level (.5)), b = db (x.level (2)); x.e->noteOff (45, 0); x.level (6); const double c = db (x.level (1));
      check (q < -60 && b > -40 && c < b - 30, fmt ("Gate: silent %.0f dB, key down %.0f (first half second) and %.0f dB, after release %.0f dB", q, a, b, c)); }
    for (int n : {33, 45, 57}) { Run x; x.e->noteMode = NOTES_GATE; x.e->knob[kBody] = 0; x.e->knob[kRevMix] = 0; x.e->knob[kEchoSend] = 0; x.e->knob[kHighPass] = 0; x.e->noteOn (n, 1, 0); x.level (3); const double hz = x.pitch (), w = 440 * std::pow (2, (n - 69) / 12.0); printf ("  note %d: %.1f Hz sounds, string set to %.1f Hz (%+.0f cents)\n", n, hz, w, 1200 * std::log2 (hz / w)); }
    { Run x; x.e->onlyWhilePlaying = true; x.e->reset (); const double a = x.level (2, false); const double b = db (x.level (6, true)); x.level (2, false); const double c = x.level (8, false); const double d = db (x.level (6, true)); check (a == 0 && c == 0 && b > -40 && d > -40, fmt ("Run = Transport: silent when stopped, %.1f dB playing, %.1f dB after restart", b, d)); }
    { Run a, b; a.e->drift = 1; a.level (30); b.level (30); double d = 0; for (int k = 0; k < 400; k++) { a.e->process (a.l, a.r, 256, true); b.e->process (b.l, b.r, 256, true); for (int i = 0; i < 256; i++) d = std::max (d, (double)fabsf (a.l[i] - b.l[i])); } check (d > .01, "Drift changes the sound"); double lo = 99, hi = -99; for (int k = 0; k < 60; k++) { const double v = db (a.level (2)); lo = std::min (lo, v); hi = std::max (hi, v); } printf ("  Drift 100 %%: level over 2 minutes between %.1f and %.1f dB\n", lo, hi); }
    double pk = 0, mins = 0; long nan = 0;
    for (double sr : {22050., 44100., 48000., 96000., 192000.}) { Run x (sr); for (long p = 0; p < sr * 240;) { for (int k = 0; k < kNumKnobs; k++) if (rnd () < .003) x.e->knob[k] = rnd () < .2 ? (float)(rnd () > .5) : (float)rnd (); if (rnd () < .001) x.e->noteMode = (int)(rnd () * 3); if (rnd () < .01) x.e->noteOn ((int)(rnd () * 128), (float)rnd (), (int)(rnd () * 600)); if (rnd () < .01) x.e->noteOff ((int)(rnd () * 128), 0);
            if (rnd () < .001) { x.e->drift = (float)rnd (); x.e->driftSpeed = (float)rnd (); x.e->strike = (float)rnd (); x.e->glide = (float)(rnd () * 5); x.e->echoHalf = rnd () < .5; x.e->onlyWhilePlaying = rnd () < .5; } const int n = 1 + (int)(rnd () * 512); x.e->process (x.l, x.r, n, rnd () < .95); for (int i = 0; i < n; i++) { if (!std::isfinite (x.l[i]) || !std::isfinite (x.r[i])) nan++; pk = std::max (pk, (double)std::max (fabsf (x.l[i]), fabsf (x.r[i]))); } p += n; } mins += 4; }
    check (nan == 0 && pk <= 1, fmt ("soak: %.0f minutes at 22 to 192 kHz, %.0f bad samples, peak %.1f dBFS", mins, nan, db (pk)));
    { Run x; for (float& k : x.e->knob) k = 1; x.e->knob[kPitch] = .3f; double top = 0; for (int k = 0; k < 90; k++) top = std::max (top, x.level (10)); check (std::isfinite (top) && top < 1, fmt ("all knobs at 100 %%, 15 minutes: at most %.1f dB rms", db (top))); }
    { double best = 9; for (int k = 0; k < 5; k++) { Run x; x.e->drift = .5f; const auto t = std::chrono::steady_clock::now (); x.level (20); best = std::min (best, std::chrono::duration<double> (std::chrono::steady_clock::now () - t).count () / 20); } printf ("  load %.2f %% of one core\n", best * 100); }
    return bad;
}
static int wav (int argc, char** argv) {
    static const char* names[kNumKnobs] = {"pitch", "feedback", "body", "lowpass", "highpass", "revmix", "revdecay", "send", "time", "echofb", "volume"}; Run x; double sec = atof (argv[3]);
    for (int i = 4; i < argc; i++) { char* q = strchr (argv[i], '='); if (!q) continue; const std::string n (argv[i], q); const float v = (float)atof (q + 1); for (int k = 0; k < kNumKnobs; k++) if (n == names[k]) x.e->knob[k] = v; if (n == "drift") x.e->drift = v; if (n == "speed") x.e->driftSpeed = v; }
    x.e->reset (); FILE* f = fopen (argv[2], "wb"); double s = 0, pk = 0; long n = 0; for (long p = 0; p < sec * 48000; p += 256) { x.e->process (x.l, x.r, 256, true); for (int i = 0; i < 256; i++) { fwrite (x.l + i, 4, 1, f); fwrite (x.r + i, 4, 1, f); if (p > sec * 24000) { s += x.l[i] * x.l[i]; n++; } pk = std::max (pk, (double)fabsf (x.l[i])); } } fclose (f); printf ("second half %.1f dB rms, peak %.1f dBFS\n", db (std::sqrt (s / n)), db (pk)); return 0;
}
int main (int argc, char** argv) { const std::string m = argc > 1 ? argv[1] : ""; if (m == "compare" && argc > 2) return compare (argv[2]); if (m == "play") return play (); if (m == "tune") return tune (); if (m == "wav" && argc > 3) return wav (argc, argv); printf ("usage: see the top of test_huiver.cpp\n"); return 1; }
