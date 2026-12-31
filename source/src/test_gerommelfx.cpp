// Tests of GerommelFX. Its kicks come from Gerommel and Kelder.
#include "gerommelfx_player.h"
#include "gerommel_player.h"
#include "kelder_engine.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <random>
#include <string>
namespace G = gerommel; namespace K = kelder; typedef std::vector<float> V;
static int bad = 0; static void check (bool ok, const std::string& s) { printf ("%s  %s\n", ok ? "ok  " : "FAIL", s.c_str ()); if (!ok) bad++; }
static double db (const V& x) { double s = 1e-14; for (float v : x) s += v * v; return 10 * std::log10 (s / x.size ()); }
static const double kTempo = 120, kPer = kTempo / 60 / 48000;
// the bare kick of a Gerommel preset, on every beat
static V kicks (int preset, int n) { G::Kick k; double p[G::kNumParams]; G::presetValues (preset, p); V x (n); for (int i = 0; i < n; i++) { if (i % 24000 == 0) k.hit (1, p[G::pPitch], p); x[i] = (float)k.next (p[G::pKickDrive] * .01); } return x; }
struct Fx { std::unique_ptr<G::FxPlayer> f = std::make_unique<G::FxPlayer> (); V L, R; int found = 0;
    Fx (int preset = 0) { double v[G::kNumParams]; G::presetValues (preset, v); for (int i = 0; i < G::xGain; i++) if (G::inPreset (i)) f->p[i] = v[i]; f->setSampleRate (48000); }
    void go (const V& a, const V& b, bool play = true, int block = 128) { L = a; R = b; found = 0; double was = f->rumble.since; const int n = (int)a.size (); for (int i = 0; i < n; i += block) { const int c = std::min (block, n - i); f->process (&L[i], &R[i], &L[i], &R[i], c, play, i * kPer, kTempo); if (f->rumble.since < was) found++; was = f->rumble.since; } } };
int main () {
    { double worst = -999; const int n = 48000 * 8; for (int k = 0; k < G::kNumPresets; k++) { const V x = kicks (k, n); Fx f (k); f.f->p[G::pVolume] = -3; f.go (x, x); auto p = std::make_unique<G::Player> (); G::presetValues (k, p->e.p); p->e.p[G::pSeq] = 1; p->setSampleRate (48000); V L (n), R (n); for (int i = 0; i < n; i += 128) p->process (&L[i], &R[i], 128, true, i * kPer, kTempo); double e = 0, s = 1e-20; for (int i = 4800; i < n; i++) { e += std::pow (L[i] - f.L[i], 2) + std::pow (R[i] - f.R[i], 2); s += L[i] * L[i] + R[i] * R[i]; } worst = std::max (worst, 10 * std::log10 (e / s + 1e-20)); } printf ("      largest difference %.0f dB\n", worst); check (worst < -90, "fed with Gerommel's own kick, it sounds like Gerommel, in every preset"); }
    { V x = kicks (0, 48000 * 4); for (float& v : x) v *= .5f; Fx f; f.f->p[G::pRumble] = 0; f.go (x, x); check (std::fabs (db (f.L) - db (x)) < .03, "without rumble the kick comes out as loud as it went in"); }
    { V x = kicks (0, 48000 * 4), y = x; for (float& v : y) v *= .3f; Fx f (2); f.f->bypass = 1; f.go (x, y); check (f.L == x && f.R == y, "Bypass: the input, bit for bit"); }
    { const V x = kicks (0, 48000 * 8); V q = x; for (float& v : q) v *= .1f; Fx a, b; a.f->p[G::pKick] = b.f->p[G::pKick] = 0; b.f->gain = 20; a.go (x, x); b.go (q, q); printf ("      %.1f and %.1f dB\n", db (a.L), db (b.L)); check (std::fabs (db (a.L) - db (b.L)) < .1, "a quiet kick with more Gain makes the same rumble"); }
    { // finding kicks in full drum loops: Kelder's grooves with four on the floor
      for (double hz : {20000., 100.}) { int right = 0, all = 0; std::string wrong; for (int g = 0; g < K::kNumGrooves; g++) { auto e = std::make_unique<K::Engine> (); double v[K::kNumParams]; K::grooveValues (g, v); for (int i = 0; i < K::kNumParams; i++) e->p[i] = v[i]; if (e->p[K::pHits] != 4 || e->p[K::pSteps] != 16) continue; e->p[K::pFill] = 0; const int n = 24000 * 32; V L (n), R (n); for (int i = 0; i < n; i += 128) e->process (&L[i], &R[i], std::min (128, n - i), true, i * kPer, kTempo, 4, 4); Fx f; f.f->p[G::pDuckBy] = 1; f.f->listen = hz; f.go (L, R); all++; if (std::abs (f.found - 32) <= 1) right++; else wrong += std::string (" ") + K::kGrooves[g].name + " " + std::to_string (f.found); } printf ("      Listen %5.0f Hz: %d of %d grooves right (32 kicks).%s\n", hz, right, all, wrong.c_str ()); if (hz < 200) check (right == all, "Listen at 100 Hz: finds the kick in full drum grooves"); } }
    { std::mt19937 g (7); std::uniform_real_distribution<double> u (0, 1); bool ok = true; double top = 0, secs = 0; for (double sr : {22050., 44100., 48000., 96000., 192000.}) { Fx f; f.f->setSampleRate (sr); double ppq = 0, tempo = 120; bool play = true; const int n = (int)(sr / 4); V a (n), b (n); for (int k = 0; k < 600; k++) { for (int q = 0; q < 4; q++) { const int id = 1 + g () % (G::kNumFx - 1); f.f->set (id, G::fxPlain (id, u (g))); } if (g () % 9 == 0) tempo = 30 + u (g) * 200; play = g () % 10 != 0; const double amp = g () % 4 ? u (g) * 2 : 0, hz = 30 + u (g) * 300; for (int i = 0; i < n; i++) { a[i] = (float)(amp * std::sin (hz * 6.283 * i / sr)); b[i] = (float)(amp * (u (g) * 2 - 1)); } if (g () % 20 == 0) a[5] = NAN; if (g () % 20 == 0) b[9] = INFINITY; f.f->bypass = 0; for (int i = 0; i < n; i += 100) { const int c = std::min (100, n - i); f.f->process (&a[i], &b[i], &a[i], &b[i], c, play, ppq, tempo); ppq += c * tempo / 60 / sr; } secs += .25; for (int i = 0; i < n; i++) { ok &= std::isfinite (a[i]) && std::isfinite (b[i]); top = std::max (top, (double)std::max (std::fabs (a[i]), std::fabs (b[i]))); } } } printf ("      %.0f minutes, peak %.3f\n", secs / 60, top); check (ok && top <= 1, "random use at 22 to 192 kHz, with broken input: no bad samples, never over full scale"); }
    { const V x = kicks (0, 48000 * 20); Fx f (2); f.f->listen = 100; auto t = std::chrono::steady_clock::now (); f.go (x, x); printf ("      load: %.1f %% of one core on this machine\n", std::chrono::duration<double> (std::chrono::steady_clock::now () - t).count () * 5); }
    printf ("%s\n", bad ? "FAILED" : "all passed"); return bad;
}
