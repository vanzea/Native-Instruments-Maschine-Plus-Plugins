// Diep for the browser: src/diep_engine.h compiled to WebAssembly, plus a 16-step sequencer.
// Engine 0 plays; engine 1 only draws the picture (dp_render).
#include "../src/diep_engine.h"
#define EXPORT(name) extern "C" __attribute__ ((export_name (#name)))
static diep::Engine* E[2]; static float out[1024], pic[96000], picClean[96000]; static double sr = 48000, bpm = 120, swing = 0;
struct Step { int state = 0, note = 33, accent = 0, slide = 0; }; static Step st[16];        // state: 0 rest, 1 note, 2 hold
static bool playing = false; static double toNext = 0, toOff = -1; static int pos = 0, now = -1, sounding = -1;
EXPORT (dp_init) void dp_init (double r) { sr = r; for (auto*& e : E) { if (!e) e = new diep::Engine; e->setSampleRate (r); } }
EXPORT (dp_plain) double dp_plain (int id, double n) { return diep::toPlain (id, n); }
EXPORT (dp_set) void dp_set (int id, double n) { if (id >= 0 && id < diep::kNumParams) for (auto* e : E) e->p[id] = diep::toPlain (id, n); }
EXPORT (dp_note) void dp_note (int note, double vel) { if (vel > 0) E[0]->noteOn (note, vel, 0); else E[0]->noteOff (note, 0); }
EXPORT (dp_step) void dp_step (int i, int state, int note, int accent, int slide) { st[i & 15] = {state, note, accent, slide}; }
EXPORT (dp_tempo) void dp_tempo (double b, double s) { bpm = b; swing = s; }
EXPORT (dp_play) void dp_play (int on) { playing = on; pos = 0; toNext = 0; toOff = -1; now = -1; if (sounding >= 0) { E[0]->noteOff (sounding, 0); sounding = -1; } }
static void step (int at) {
    const Step& x = st[pos]; const Step& next = st[(pos + 1) & 15]; now = pos;
    const double len = 60 / bpm / 4 * sr * (pos & 1 ? 1 - swing : 1 + swing);
    if (x.state == 1) {
        const int old = sounding; const bool slide = x.slide && old >= 0;
        if (old >= 0 && (!slide || old == x.note)) E[0]->noteOff (old, at);
        E[0]->noteOn (x.note, x.accent ? 1.0 : 0.7, at); if (slide && old != x.note) E[0]->noteOff (old, at);
        sounding = x.note;
    }
    if (x.state == 0 && sounding >= 0) { E[0]->noteOff (sounding, at); sounding = -1; }
    toOff = sounding >= 0 && !(next.state == 2 || (next.state == 1 && next.slide)) ? toNext + len * 0.85 : -1;     // hold and slide run into the next step
    toNext += len; pos = (pos + 1) & 15;
}
EXPORT (dp_process) float* dp_process (int n) {
    if (playing) {
        while (toNext < n) { if (toOff >= 0 && toOff <= toNext) { E[0]->noteOff (sounding, (int)toOff); sounding = -1; toOff = -1; } step ((int)toNext); }
        if (toOff >= 0 && toOff < n) { E[0]->noteOff (sounding, (int)toOff); sounding = -1; toOff = -1; }
        toNext -= n; if (toOff >= 0) toOff -= n;
    }
    E[0]->process (out, n); return out;
}
EXPORT (dp_now) int dp_now () { return playing ? now : -1; }
EXPORT (dp_seen) double dp_seen (int k) { return k == 0 ? E[0]->seenHz : k == 1 ? E[0]->seenSine : E[0]->seenBody; }
// Picture of one note: n samples, key held for 'hold' samples. Returns the pitch at the end of the hold.
EXPORT (dp_render) double dp_render (int note, int hold, int n) {
    E[1]->reset (); E[1]->noteOn (note, 1, 0); double hz = 0; if (n > 96000) n = 96000;
    for (int i = 0; i < n;) { int m = i < hold ? hold - i : n - i; if (m > 256) m = 256; if (i == hold) E[1]->noteOff (note, 0); E[1]->process (pic + i, m, picClean + i); i += m; if (i == hold) hz = E[1]->seenHz; }
    return hz;
}
EXPORT (dp_pic) float* dp_pic () { return pic; }
EXPORT (dp_pic_clean) float* dp_pic_clean () { return picClean; }
// level of one frequency in the picture (Hann window)
EXPORT (dp_tone) double dp_tone (double hz, int from, int n, int clean) { const float* y = (clean ? picClean : pic) + from; double r = 0, m = 0; for (int i = 0; i < n; i++) { const double w = 0.5 - 0.5 * std::cos (2 * diep::kPi * i / n), ph = 2 * diep::kPi * hz * i / sr; r += y[i] * w * std::cos (ph); m += y[i] * w * std::sin (ph); } return 4 * std::sqrt (r * r + m * m) / n; }
