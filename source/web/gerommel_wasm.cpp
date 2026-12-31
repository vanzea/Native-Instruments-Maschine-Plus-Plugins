// Gerommel for the browser: src/gerommel_engine.h compiled to WebAssembly, plus a 16-step kick pattern and a
// sample player for your own kick. Player 0 makes sound; player 1 only draws the picture.
#include "../src/gerommel_engine.h"
#define EXPORT(name) extern "C" __attribute__ ((export_name (#name)))
using namespace gerommel;
static bool steps[16] = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0}; static double bpm = 132; static int hear = 0;
static std::vector<float> smp; static double smpRate = 48000; static bool own = false;
struct Player {
    Engine e; double sr = 48000, bar = 0; bool playing = false; int last = -1; struct V { double at = -1, fade = 1; bool dying = false; } v[2]; int cur = 0;
    double sample () { double y = 0; for (V& x : v) if (x.at >= 0) { const size_t i = (size_t)x.at; if (i + 1 >= smp.size () || x.fade <= 0) { x.at = -1; continue; } const double f = x.at - i; y += (smp[i] * (1 - f) + smp[i + 1] * f) * x.fade; if (x.dying) x.fade -= 1 / (0.003 * sr); x.at += smpRate / sr; } return y; }
    void next (double& l, double& r) {
        const double beat = 60 / bpm * sr; bool hit = false;
        if (playing) { const int s = (int)(bar * 16) & 15; if (s != last) { last = s; hit = steps[s]; } }
        if (hit && own) { v[cur].dying = true; cur ^= 1; v[cur] = V (); v[cur].at = 0; }
        const double x = own ? sample () : 0, ph = bar * 4 - std::floor (bar * 4);
        e.next (x, x, hit && !own ? 1 : 0, 60, ph, beat, !playing || e.p[pDuckBy] > 0.5, hit, false, l, r);
        if (playing) { bar += 1 / (4 * beat); if (bar >= 1) bar -= 1; }
    }
    void start (bool on) { playing = on; bar = 0; last = -1; }
};
static Player* P[2]; static float outL[1024], outR[1024], pic[4][2048];
EXPORT (gm_init) void gm_init (double r) { for (int k = 0; k < 2; k++) { if (!P[k]) P[k] = new Player; P[k]->sr = k ? 24000 : r; P[k]->e.setSampleRate (P[k]->sr); } }
EXPORT (gm_count) int gm_count () { return kNumParams; }
EXPORT (gm_plain) double gm_plain (int id, double n) { return toPlain (id, n); }
EXPORT (gm_norm) double gm_norm (int id, double v) { return toNorm (id, v); }
EXPORT (gm_preset) double gm_preset (int k, int id) { double v[kNumParams]; presetValues (k, v); return toNorm (id, v[id]); }
EXPORT (gm_set) void gm_set (int id, double n) { if (id < 0 || id >= kNumParams) return; P[0]->e.p[id] = toPlain (id, n); if (id != pFreeze && id != pVolume) P[1]->e.p[id] = toPlain (id, n); }
EXPORT (gm_step) void gm_step (int i, int on) { steps[i & 15] = on; }
EXPORT (gm_tempo) void gm_tempo (double b) { bpm = b; }
EXPORT (gm_hear) void gm_hear (int h) { hear = h; }
EXPORT (gm_play) void gm_play (int on) { P[0]->start (on); }
EXPORT (gm_sample) float* gm_sample (int n, double rate) { own = false; smp.assign (n, 0.f); smpRate = rate; return smp.data (); }
EXPORT (gm_own) void gm_own (int on) { own = on && smp.size () > 1; }
EXPORT (gm_pos) double gm_pos () { return P[0]->playing ? P[0]->bar : -1; }
EXPORT (gm_left) float* gm_left () { return outL; }
EXPORT (gm_right) float* gm_right () { return outR; }
EXPORT (gm_process) void gm_process (int n) {
    Engine& e = P[0]->e; static double m[3] = {1, 0, 0};
    for (int i = 0; i < n; i++) { double l, r; P[0]->next (l, r); for (int k = 0; k < 3; k++) m[k] += ((hear == k) - m[k]) * 0.002; outL[i] = (float)(l * m[0] + e.outKick * m[1] + e.outRumL * m[2]); outR[i] = (float)(r * m[0] + e.outKick * m[1] + e.outRumR * m[2]); }
}
// Picture: play three bars, keep the third. pic 0/1: lowest/highest value of the kick per column, 2/3: of the rumble.
EXPORT (gm_draw) float* gm_draw (int cols) {
    Player& q = *P[1]; q.e.setSampleRate (q.sr); q.v[0] = q.v[1] = Player::V (); q.start (true); const double len = 240 / bpm * q.sr; const long n = (long)len;
    for (int c = 0; c < cols; c++) for (int k = 0; k < 4; k++) pic[k][c] = 0;
    for (long i = 0; i < 3 * n; i++) { double l, r; q.next (l, r); if (i < 2 * n) continue; const int c = (int)((i - 2 * n) * (double)cols / n); const float a = (float)q.e.outKick, b = (float)((q.e.outRumL + q.e.outRumR) * 0.5);
        pic[0][c] = std::min (pic[0][c], a); pic[1][c] = std::max (pic[1][c], a); pic[2][c] = std::min (pic[2][c], b); pic[3][c] = std::max (pic[3][c], b); }
    return pic[0];
}
