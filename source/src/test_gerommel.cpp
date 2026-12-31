// Tests of Gerommel's player and engine.   test_gerommel [reference.f32 from tools/gerommel_reference.js]
#include "gerommel_player.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
using namespace gerommel; typedef std::vector<float> V;
static int bad = 0; static void check (bool ok, const std::string& s) { printf ("%s  %s\n", ok ? "ok  " : "FAIL", s.c_str ()); if (!ok) bad++; }
struct Run { std::unique_ptr<Player> p = std::make_unique<Player> (); double sr = 48000, ppq = 0, tempo = 120; bool play = true; V L, R;
    Run (int preset = 0, double s = 48000) : sr (s) { presetValues (preset, p->e.p); p->setSampleRate (s); }
    void go (double sec, int block = 128) { const int n = (int)(sec * sr); L.assign (n, 0); R.assign (n, 0); for (int i = 0; i < n; i += block) { const int c = std::min (block, n - i); p->process (&L[i], &R[i], c, play, ppq, tempo); if (play) ppq += c * tempo / 60 / sr; } }
    double db () { double s = 1e-14; for (size_t i = 0; i < L.size (); i++) s += L[i] * L[i] + R[i] * R[i]; return 10 * std::log10 (s / L.size () / 2); } };
int main (int argc, char** a) {
    if (argc > 1) { FILE* f = fopen (a[1], "rb"); double worst = -999; V x (2 * 128 * 6000); for (int k = 0; k < kNumPresets && f; k++) { if (fread (x.data (), 4, x.size (), f) != x.size ()) { worst = 0; break; } Run r (k); r.p->e.p[pSeq] = 1; r.go (16); double er = 0, s = 1e-20; for (size_t i = 0; i < r.L.size (); i++) { const double d = r.L[i] - x[2 * i], e = r.R[i] - x[2 * i + 1]; er += d * d + e * e; s += 2 * x[2 * i] * x[2 * i]; } const double q = 10 * std::log10 (er / s + 1e-20); printf ("      %-14s difference %.0f dB\n", kPresets[k].name, q); worst = std::max (worst, q); } check (f && worst < -60, "all presets sound as on the browser page"); }
    { Run a (1), b (1); a.p->e.p[pSeq] = b.p->e.p[pSeq] = 1; a.tempo = b.tempo = 131.7; a.go (8, 64); b.go (8, 511); double er = 0, s = 0; for (size_t i = 0; i < a.L.size (); i++) { er += std::pow (a.L[i] - b.L[i], 2); s += a.L[i] * a.L[i]; } check (er / s < 1e-7, "the block size makes no difference"); }
    { Run r; r.play = false; r.go (1); const double before = r.db (); r.p->noteOn (36, .9, 77); r.go (.1); int at = 0; while (at < (int)r.L.size () && std::fabs (r.L[at]) < 1e-6) at++; check (before < -120 && at >= 77 && at < 81, "silent until a note; the kick starts on its sample"); }
    { Run r; r.go (4); check (r.db () < -120, "Kick Seq off: nothing plays without notes"); }
    { // count the kicks that start: 4 bars, looping one bar, and with a jump
      auto kicks = [] (double loop, double jump) { Run r; r.p->e.p[pSeq] = 1; r.p->e.p[pRumble] = 0; r.tempo = 133; int c = 0; double last = 0; const int n = (int)(16 * 60 / 133. * 48000 / 100); V L (100), R (100); int since = 999; for (int b = 0; b < n; b++) { r.p->process (L.data (), R.data (), 100, true, r.ppq, 133); r.ppq += 100 * 133 / 60. / 48000; if (loop > 0 && r.ppq >= loop) r.ppq -= loop; if (jump > 0 && b == n / 2) r.ppq = jump; const double ph = r.p->e.kick.v[r.p->e.kick.cur].t; since++; if (ph >= 0 && ph < last) { c++; since = 0; } else if (b == 0 && ph >= 0) c++; last = ph; } return c; };
      const int x = kicks (0, 0), y = kicks (4, 0), z = kicks (0, 40); printf ("      16 beats: %d kicks, looped %d, with a jump %d\n", x, y, z); check (x == 16 && y == 16 && z >= 16 && z <= 17, "4 on floor: one kick per beat, also when Maschine loops"); }
    { Run r; r.p->e.p[pKeyTrack] = 1; double hz[2]; for (int k = 0; k < 2; k++) { r.p->noteOn (60 + 12 * k, 1, 0); r.go (.01); hz[k] = r.p->e.kick.v[r.p->e.kick.cur].hz; } check (std::fabs (hz[0] - 48) < .01 && std::fabs (hz[1] - 96) < .01, "Key Track: an octave up is twice the pitch"); }
    { std::mt19937 g (5); std::uniform_real_distribution<double> u (0, 1); bool ok = true; double top = 0, secs = 0; for (double sr : {22050., 44100., 48000., 96000., 192000.}) { Run r (0, sr); for (int b = 0; b < 700; b++) { for (int k = 0; k < 4; k++) { const int id = 1 + g () % (kNumParams - 1); if (id != pVolume) r.p->e.p[id] = toPlain (id, u (g)); } if (g () % 9 == 0) r.tempo = 30 + u (g) * 200; r.play = g () % 10 != 0; if (g () % 8 == 0) r.ppq = std::floor (r.ppq / 4) * 4; for (int k = g () % 3; k > 0; k--) r.p->noteOn (g () % 128, u (g), g () % 200); r.go (.25); secs += .25; for (size_t i = 0; i < r.L.size (); i++) { ok &= std::isfinite (r.L[i]) && std::isfinite (r.R[i]); top = std::max (top, (double)std::max (std::fabs (r.L[i]), std::fabs (r.R[i]))); } } } printf ("      %.0f minutes, peak %.3f\n", secs / 60, top); check (ok && top <= 1, "random use at 22 to 192 kHz: no bad samples, never over full scale"); }
    { Run r (2); r.p->e.p[pSeq] = 1; r.go (1); auto t = std::chrono::steady_clock::now (); r.go (20); printf ("      load: %.1f %% of one core on this machine\n", std::chrono::duration<double> (std::chrono::steady_clock::now () - t).count () * 5); }
    printf ("%s\n", bad ? "FAILED" : "all passed"); return bad;
}
