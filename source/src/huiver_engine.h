// Huiver - feedback drone synthesizer engine (header only)
//
// A port of Audrey II, the open-source "droning horroscape generator" for the Daisy Seed:
//   https://github.com/Synthux-Academy/Audrey-II  (commit e8a1854)
//   Copyright (c) 2026 Synthux Academy; concept and firmware Nick Donaldson, design Roey Tsemah. MIT.
// with parts of DaisySP: Copyright (c) 2020 Electrosmith, Corp. MIT; its overdrive, soft clipper and
// limiter come from Mutable Instruments code by Emilie Gillet. MIT. The texts are in licences/.
// The reverb is a separate file with another licence, see huiver_reverb.h.
//
// HOW IT SOUNDS THE WAY IT DOES
//
//   inaudible noise --> string --> overdrive --> low-pass --> high-pass --> reverb (mix) --+--> echo --> out
//        ^                                                                                 |
//        +------------------------ short delay ("body") <-- FEEDBACK gain <----------------+
//
// Nothing plucks the string. It gets noise at -90 dB, far too soft to hear. Only when Feedback is
// turned up does the loop start to sing: whatever tone passes round the loop with a gain above one
// grows until the overdrive holds it. Which tone wins depends on every knob in the loop, so turning
// one makes the drone slide, jump or break up. All of it runs twice, for left and right; the right
// loop is 4 samples shorter, which gives the stereo image.
//
// With the added controls at rest (no notes, Drift 0, Run Always) the output is the firmware's,
// bit for bit (src/test_huiver.cpp compares it with the original source code).
//
// ADDED FOR THE MASCHINE+
//   Notes     a note sets the pitch of the string; in Gate mode the loop only sings while a key is held
//   Strike    a burst of noise into the string at each note, so it answers at once
//   Glide     the time the pitch takes (the firmware has a fixed 0.2 s)
//   Drift     four knobs of the loop wander slowly by themselves
//   Run       always, or only while the host plays
#pragma once
#include "huiver_reverb.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>
#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

namespace huiver {

static const float kPiF = 3.1415927410125732421875f;
inline float clampf (float x, float lo, float hi) { return std::min (std::max (x, lo), hi); }
inline float dbToLin (float db) { return expf (2.302585092994046f * (db * 0.05f)); }
inline float noteToHz (float m) { return powf (2, (m - 69.0f) / 12.0f) * 440.0f; }
inline float softLimit (float x) { return x * (27.f + x * x) / (27.f + 9.f * x * x); }
inline float softClip (float x) { return x < -3.0f ? -1.0f : x > 3.0f ? 1.0f : softLimit (x); }
// Coefficient of a smoothing filter that is within 0.1 % of its target after t60 seconds.
inline float smoothCoef (float seconds, float rate) { return seconds <= 0 ? 1.f : std::min (1.0f / (seconds * rate), 1.0f); }
inline float smoothCoef60 (float t60, float rate) { return smoothCoef (t60 * 0.1447597f, rate); }

// ================================================================== knobs of the original
// The firmware's eleven knobs with its ranges, curves and smoothing times. Position 0..1 -> value.
enum Knob { kPitch, kFeedback, kBody, kLowPass, kHighPass, kRevMix, kRevDecay, kEchoSend, kEchoTime, kEchoFb, kVolume, kNumKnobs };
enum Curve { LINEAR, SQUARE, LOG };
struct KnobDef { float min, max, smooth; Curve curve; };
static const KnobDef kKnobs[kNumKnobs] = {
    {16.f, 72.f, 0.2f, LINEAR},       // string pitch, note number
    {-60.f, 12.f, 0.05f, LINEAR},     // loop gain, dB
    {0.001f, 0.1f, 1.0f, SQUARE},     // body delay, s
    {100.f, 18000.f, 0.05f, LOG},     // low-pass in the loop, Hz
    {10.f, 4000.f, 0.05f, LOG},       // high-pass in the loop, Hz
    {0.f, 1.f, 0.05f, LINEAR},        // reverb mix
    {0.2f, 1.f, 0.05f, LINEAR},       // reverb feedback, after the bend below
    {0.f, 1.f, 0.05f, SQUARE},        // echo send
    {0.05f, 5.f, 0.1f, SQUARE},       // echo time, s
    {0.f, 1.5f, 0.05f, LINEAR},       // echo feedback; above 1 it grows into saturation
    {0.f, 1.f, 0.05f, SQUARE},        // output level
};
inline float knobValue (int k, float n) {
    const KnobDef& d = kKnobs[k];
    if (k == kRevDecay) n = expm1f (n * -3.0f) / expm1f (-3.0f);   // more travel for the long decays
    n = clampf (n, 0.f, 1.f);
    if (d.curve == SQUARE) return clampf (d.min + (n * n) * (d.max - d.min), d.min, d.max);
    if (d.curve == LOG) { const float a = 1.f / log10f (d.max / d.min); return clampf (d.min * powf (10, n / a), d.min, d.max); }
    return clampf (d.min + n * (d.max - d.min), d.min, d.max);
}

// ================================================================== building blocks
// Delay line written backwards, so "delay" samples ago is at write + delay.
struct Delay {
    std::vector<float> line; int size = 1, w = 0;
    void init (int n) { size = n; w = 0; line.assign (n, 0.f); }
    void write (float x) { line[w] = x; if (--w < 0) w = size - 1; }
    float at (int d) const { d += w; while (d >= size) d -= size; return line[d]; }
    float read (float delay) const { const int i = (int)delay; const float f = delay - (float)i, a = at (i), b = at (i + 1); return a + (b - a) * f; }
    float readHermite (float delay) const {     // smoother: used for the string, where it sets the pitch
        const int i = (int)delay; const float f = delay - (float)i, xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
        const float c = (x1 - xm1) * 0.5f, v = x0 - x1, ww = c + v, a = ww + v + (x2 - x0) * 0.5f, b = ww + a;
        return (((a * f) - b) * f + c) * f + x0;
    }
};

// Karplus-Strong string: a delay one period long that feeds itself through a mild low-pass.
struct String {
    Delay d; float freq = 0.01f, c1 = 0, c2 = 0, last = 0, dcIn = 0, dcOut = 0, dcGain = 0.99f;
    void init (float sr) {
        d.init (sr <= 48000 ? 8192 : 8192 * (int)std::ceil (sr / 48000)); last = dcIn = dcOut = 0;
        dcGain = sr == 48000 ? 0.99f : 1 - 0.01f * 48000 / sr;       // fixed in the firmware, which only runs at 48 kHz
        const float b = 2.0f - cosf ((2.0f * kPiF) * 8000.0f / sr); c2 = b - sqrtf (b * b - 1.0f); c1 = 1.0f - c2;
    }
    void setFreq (float hz, float sr) { freq = clampf (hz / sr, 0.f, .25f); }
    float process (float in) {
        const float delay = clampf (1.0f / freq, 4.f, d.size - 4.0f);
        float s = d.readHermite (delay); s += in; s = clampf (s, -20.f, 20.f);
        const float out = s - dcIn + (dcGain * dcOut); dcOut = out; dcIn = s;      // no DC may build up
        s = out * 0.8f;
        s = c1 * s + c2 * last; last = s;
        d.write (s);
        return s;
    }
};

// Second-order filter for two channels.
struct Biquad {
    float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, s1[2] = {}, s2[2] = {};
    enum Type { LP, HP, BP };
    void set (Type t, float sr, float hz, float q) {
        hz = clampf (hz, 1.f, sr * 0.5f);
        if (sr < 48000) hz = std::min (hz, sr * 0.45f);   // 18 kHz is too near the limit at low sample rates
        const float K = tanf (kPiF * hz * (1.0f / sr)), K2 = K * K, norm = 1.0f / (1.0f + (K / q) + K2);
        if (t == HP) { b0 = norm; b1 = -2.0f * b0; b2 = b0; } else if (t == BP) { b0 = (K / q) * norm; b1 = 0; b2 = -b0; } else { b0 = K2 * norm; b1 = 2.0f * b0; b2 = b0; }
        a1 = 2.0f * (K2 - 1.0f) * norm; a2 = (1.0f - (K / q) + K2) * norm;
    }
    float process (float in, int c) { const float y = b0 * in + s1[c]; s1[c] = s2[c] + in * b1 - a1 * y; s2[c] = b2 * in - a2 * y; return y; }
    void clear () { s1[0] = s1[1] = s2[0] = s2[1] = 0; }
};

// Tape-like echo: band-passed and soft-clipped on every pass, and it bends in pitch when the time changes.
struct Echo {
    Delay d; Biquad bp; float now = 5.f;
    void init (float sr) { d.init ((int)(sr * 5)); bp.clear (); bp.set (Biquad::BP, sr, 800.f, 1.f); now = 5.f; }
    float process (float in, float target, float coef, float fb, float sr) {
        now += coef * (target - now);
        const float t = now * sr; const int i = (int)t; const float f = t - (float)i; const int j = i < d.size ? i : d.size - 1;
        const float a = d.at (j), b = d.at (j + 1);
        const float out = softClip (bp.process (a + (b - a) * f, 0));
        d.write (out * fb + in);
        return out;
    }
};

// Peak limiter at the end, as in the firmware: it also gives the last bit of rounding.
struct Limiter {
    float peak = 0.5f, up = 0.05f, down = 0.00002f;
    void init (float sr) { peak = 0.5f; up = sr == 48000 ? 0.05f : std::min (1.f, 0.05f * 48000 / sr); down = sr == 48000 ? 0.00002f : 0.00002f * 48000 / sr; }
    float process (float x) {
        const float pre = x * 0.7f, e = fabsf (pre) - peak; peak += (e > 0 ? up : down) * e;
        const float gain = peak <= 1.0f ? 1.0f : 1.0f / peak;
        return softLimit (pre * gain * 0.7f);
    }
};

// ================================================================== the instrument
enum NoteMode { NOTES_OFF, NOTES_PITCH, NOTES_GATE };
class Engine {
public:
    // Settings; may change at any time between calls of process().
    float knob[kNumKnobs] = {0.31f, 0.88f, 0.28f, 0.58f, 0.33f, 0.42f, 0.53f, 0.47f, 0.92f, 0.42f, 0.7f};   // positions 0..1
    bool echoHalf = false;            // the original's switch: halves the position of Echo Time
    int noteMode = NOTES_PITCH;
    float glide = 0.2f;               // s
    float strike = 0.3f;              // 0..1
    float release = 1.0f;             // s, Gate mode
    float drift = 0, driftSpeed = 0.4f;   // 0..1
    bool onlyWhilePlaying = false;

    void setSampleRate (float s) { sr = s > 1000 ? s : 48000; }
    void reset () {
        for (int c = 0; c < 2; c++) { str[c].init (sr); body[c].init ((int)(12000 * std::max (1.f, sr / 48000))); echo[c].init (sr); lim[c].init (sr); }
        verb.init (sr); verb.setLowpass (12000.0f); lp.clear (); hp.clear ();
        // overdrive at 0.4, worked out once
        const float dr = 2.f * 0.4f, d2 = dr * dr, a = dr * 0.5f, b = d2 * d2 * dr * 24.0f; pre = a + (b - a) * d2;
        post = 1.0f / softClip (0.33f + (dr * (2.0f - dr)) * (pre - 0.33f));
        noise = 1; noiseAmp = dbToLin (-90.0f); bodyNow = 1000.f; tick = 0; first = true; gate = noteMode == NOTES_GATE ? 0.f : 1.f; held = 0; notePitch = -1; nq = 0;
        burst = 0; run = onlyWhilePlaying ? 0.f : 1.f; clean = 0; dirty = true; for (float& v : last) v = -1e9f; for (int k = 0; k < 4; k++) { from[k] = 0; to[k] = 0; phase[k] = 0.25f * k; }
        lastPitchKnob = knob[kPitch];
    }
    void noteOn (int note, float vel, int offset) { push (note, vel, offset); }
    void noteOff (int note, int offset) { push (note, 0, offset); }
    int keysHeld () const { return held; }

    void process (float* outL, float* outR, int n, bool playing) {
#if defined(__SSE2__)
        const unsigned int csr = _mm_getcsr (); _mm_setcsr (csr | 0x8040);   // numbers too small to hear count as zero
#endif
        // turning Pitch by hand takes over from the last note
        if (knob[kPitch] != lastPitchKnob) { lastPitchKnob = knob[kPitch]; notePitch = -1; }
        if (noteMode == NOTES_OFF) { notePitch = -1; held = 0; }
        const bool want = !onlyWhilePlaying || playing;
        if (!want && run == 0) { idle (n); for (int i = 0; i < n; i++) outL[i] = outR[i] = 0; events (n); }
        else {
            if (want && clean > 0) finishClean ();
            const float up = 1 / (0.02f * sr), down = 1 / (1.5f * sr);
            for (int i = 0; i < n; i++) {
                for (int k = 0; k < nq;) if (q[k].at <= i) { play (q[k]); drop (k); } else k++;
                if (tick == 0) control ();
                tick = (tick + 1) & 3;
                float l, r; sample (l, r);
                if (want) { if (run < 1) run = std::min (1.f, run + up); } else run = std::max (0.f, run - down);
                if (run < 1) { l *= run; r *= run; }
                outL[i] = l; outR[i] = r;
            }
            for (int k = 0; k < nq; k++) q[k].at -= n;
            dirty = true;
        }
#if defined(__SSE2__)
        _mm_setcsr (csr);
#endif
    }

private:
    // ---- control rate: every 4 samples, the firmware's block size
    void control () {
        const float rate = sr / 4;
        if (drift > 0 && --driftCount <= 0) { driftCount = 64; wander (64 / rate); }
        float v[kNumKnobs];
        for (int k = 0; k < kNumKnobs; k++) {
            float pos = knob[k];
            if (k == kEchoTime && echoHalf) pos *= 0.5f;
            if (drift > 0) { const int t = k == kBody ? 0 : k == kLowPass ? 1 : k == kHighPass ? 2 : k == kFeedback ? 3 : -1; if (t >= 0) pos = clampf (pos + wobble[t] * drift, 0.f, 1.f); }
            if (pos != posSeen[k] || first) { posSeen[k] = pos; target[k] = knobValue (k, pos); }
            float tg = target[k], sm = kKnobs[k].smooth;
            if (k == kPitch) { if (notePitch >= 0) tg = notePitch; sm = glide; }
            if (first) value[k] = tg; else value[k] += smoothCoef60 (sm, rate) * (tg - value[k]);
            v[k] = value[k];
        }
        first = false;
        auto changed = [&] (int k) { if (v[k] == last[k]) return false; last[k] = v[k]; return true; };
        if (changed (kPitch)) { const float hz = noteToHz (v[kPitch]); str[0].setFreq (hz, sr); str[1].setFreq (hz, sr); }
        if (changed (kFeedback)) fbGain = dbToLin (v[kFeedback]);
        bodyTarget = clampf (v[kBody] * sr, 1.0f, body[0].size - 1);
        if (changed (kLowPass)) lp.set (Biquad::LP, sr, v[kLowPass], 0.9f);
        if (changed (kHighPass)) hp.set (Biquad::HP, sr, v[kHighPass], 0.9f);
        // Gate mode closes the loop when no key is held
        const float g = noteMode == NOTES_GATE && held == 0 ? 0.f : 1.f;
        if (gate != g) { gate += smoothCoef60 (g > gate ? 0.02f : release, rate) * (g - gate); if (fabsf (gate - g) < 1e-4f) gate = g; }
        // ... and shortens the reverb along with it, or a long reverb would keep ringing after the key
        verb.setFeedback (gate == 1.f ? v[kRevDecay] : v[kRevDecay] * (0.75f + 0.25f * gate));
    }
    // Drift: four random paths. Each glides to a new random point, one after the other.
    void wander (float dt) {
        const float f = 0.012f * powf (60.f, driftSpeed);     // new points per second: one in 80 s ... one in 1.4 s
        static const float depth[4] = {0.22f, 0.22f, 0.22f, 0.07f};      // body, low-pass, high-pass, feedback
        for (int k = 0; k < 4; k++) {
            phase[k] += dt * f; if (phase[k] >= 1) { phase[k] -= 1; from[k] = to[k]; seed = seed * 1664525u + 1013904223u; to[k] = (seed >> 8) / 8388608.f - 1; }
            wobble[k] = depth[k] * (from[k] + (to[k] - from[k]) * (0.5f - 0.5f * cosf (kPiF * phase[k])));
        }
    }

    // ---- one sample
    void sample (float& outL, float& outR) {
        bodyNow += smoothCoef (0.2f, sr) * (bodyTarget - bodyNow);
        noise *= 16807u; const float nz = ((float)(int32_t)noise * 4.6566129e-010f) * noiseAmp;
        float in = 0;
        if (burst > 1e-5f) { seed = seed * 1664525u + 1013904223u; in = burst * ((seed >> 8) / 8388608.f - 1); burst *= burstMul; }
        const float shorter = sr == 48000 ? 4.f : 4.f * sr / 48000;
        const float a = body[0].read (bodyNow) + nz + in, b = body[1].read (std::max (1.0f, bodyNow - shorter)) + nz + in;
        float l = softClip (pre * str[0].process (a)) * post, r = softClip (pre * str[1].process (b)) * post;
        l = lp.process (l, 0); r = lp.process (r, 1); l = hp.process (l, 0); r = hp.process (r, 1);
        float vl, vr; verb.process (l, r, vl, vr);
        l -= (l - vl) * value[kRevMix]; r -= (r - vr) * value[kRevMix];
        const float g = fbGain * gate; body[0].write (l * g); body[1].write (r * g);
        const float ec = smoothCoef (0.5f, sr), send = value[kEchoSend];
        const float el = echo[0].process (l * send, value[kEchoTime], ec, value[kEchoFb], sr), er = echo[1].process (r * send, value[kEchoTime], ec, value[kEchoFb], sr);
        l = 0.5f * (l + el); r = 0.5f * (r + er);
        outL = lim[0].process (l * value[kVolume]); outR = lim[1].process (r * value[kVolume]);
    }

    // ---- notes. The last key pressed counts; letting it go returns to one still held.
    struct Ev { int note; float vel; int at; };
    void push (int note, float vel, int at) { if (nq < kQueue) q[nq++] = {note, vel, std::max (at, 0)}; }
    void drop (int k) { for (; k + 1 < nq; k++) q[k] = q[k + 1]; nq--; }
    void events (int n) { for (int k = 0; k < nq;) if (q[k].at < n) { play (q[k]); drop (k); } else { q[k].at -= n; k++; } }
    void play (const Ev& e) {
        if (noteMode == NOTES_OFF) return;
        int w = 0; for (int k = 0; k < held; k++) if (keys[k] != e.note) keys[w++] = keys[k];     // take the key out of the list
        held = w;
        if (e.vel > 0) {
            if (held == kKeys) { for (int k = 1; k < held; k++) keys[k - 1] = keys[k]; held--; }
            keys[held++] = e.note;
            burst = strike * strike * e.vel; burstMul = expf (-1.f / (0.004f * sr));
        }
        if (held > 0) notePitch = clampf ((float)keys[held - 1], 12.f, 96.f);
    }

    // ---- stopped (Run = Transport): silence, and the old sound is wiped a piece at a time
    void idle (int n) {
        if (!dirty) return;
        const int total = echo[0].d.size; const int m = std::min (total - clean, n * 16);
        for (int c = 0; c < 2; c++) std::fill_n (echo[c].d.line.begin () + clean, m, 0.f);
        clean += m; if (clean >= total) finishClean ();
    }
    void finishClean () {
        for (int c = 0; c < 2; c++) { std::fill (echo[c].d.line.begin () + std::min (clean, echo[c].d.size), echo[c].d.line.end (), 0.f); echo[c].bp.clear ();
            str[c].init (sr); std::fill (body[c].line.begin (), body[c].line.end (), 0.f); lim[c].init (sr); }
        verb.init (sr); lp.clear (); hp.clear (); burst = 0; clean = 0; dirty = false;
        // init() of the strings leaves their pitch alone; only the sound is gone
    }

    static const int kQueue = 64, kKeys = 16;
    float sr = 48000; String str[2]; Delay body[2]; Echo echo[2]; Limiter lim[2]; Reverb verb; Biquad lp, hp;
    float pre = 1, post = 1, noiseAmp = 0, bodyNow = 1000, bodyTarget = 64, fbGain = 0, gate = 1, burst = 0, burstMul = 0, run = 1;
    float posSeen[kNumKnobs] = {}, target[kNumKnobs] = {}, value[kNumKnobs] = {}, last[kNumKnobs] = {}, notePitch = -1, lastPitchKnob = 0;
    float from[4] = {}, to[4] = {}, phase[4] = {}, wobble[4] = {}; int driftCount = 0;
    uint32_t noise = 1, seed = 20261222u; int tick = 0, held = 0, nq = 0, clean = 0; bool first = true, dirty = false; int keys[kKeys] = {}; Ev q[kQueue];
};

} // namespace huiver
