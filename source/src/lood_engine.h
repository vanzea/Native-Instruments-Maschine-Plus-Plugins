// Lood - evolving heavy-bass drum generator engine (header only, no dependencies)
// Same generator idea as Slagwerk, with low, distorted voices and a sub bass that plays a groove.
// There is no kick: it is assumed to come from another instrument. In its place sits SINE, a clean
// sine sub-tone of adjustable frequency that holds for exactly one beat.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include "groove_core.h"

namespace lood {

// The voices, in the order of the levels page and of MIDI notes 36..43. NV = number of voices.
enum Voice { SINE = 0, SNARE, SUB, GROWL, HAT, CLANK, BOOM, SWELL, NV };
static const int kSteps = 32;
static const int kNumStyles = 4;   // 0 Half, 1 Broken, 2 Lurch, 3 Sparse

// Everything the knobs control, as plain values (0..1 unless noted).
struct Macros {
    float density = 0.5f, complexity = 0.5f, evolve = 0.35f, chaos = 0.15f, fill = 0.4f, swing = 0.0f;
    float balance = 0.7f;     // drums <-> bass
    int   style = 0;
    float drive = 0.55f;      // distortion on every voice and the master
    float tone = 0.35f;       // dark <-> bright
    float decay = 0.55f;
    float space = 0.35f;      // dark reverb on snare, clank, hat, swell
    float glide = 0.3f;       // sub and growl portamento
    int   root = 2;           // 0 = C ... 11 = B (sub octave 1)
    float sineHz = 41.2f;     // frequency of the one-beat sine sub-tone
    int   seed = 1;
    bool  freeRun = false;
    float volume = 0.7f, accent = 0.6f;
    float bass = 1.0f;        // 1 = full weight; lower thins out everything below about 110 Hz
    float level[NV] = {0.9f, 0.6f, 1.0f, 0.5f, 0.25f, 0.35f, 0.8f, 0.3f};
};

// Same xorshift32 generator as groove::Rng; this copy is used for audio noise, so drawing noise
// never disturbs the pattern's random sequence.
struct Rng {
    uint32_t s = 0x12345678u;
    void seed (uint32_t v) { s = v ? v : 0x9E3779B9u; for (int i = 0; i < 4; i++) next (); }
    inline uint32_t next () { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    inline float uni () { return (next () >> 8) * (1.0f / 16777216.0f); }
    inline float bi () { return uni () * 2.f - 1.f; }
};
static inline float clamp01 (float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }
static inline float lerp (float a, float b, float t) { return a + (b - a) * t; }

struct Trigger { int voice; float vel; int delay; int pitch; int len; };   // pitch in semitones from root, len in steps

// ---------------------------------------------------------------------------
// The pattern generator. The rules live in groove::Core; this class adds the kit-specific parts.
// Besides a strength, every cell here also has a pitch and a note length.
class Generator : public groove::Core<Generator, NV, Macros> {
public:
    int8_t pitch[NV][kSteps];     // semitones from the root
    uint8_t len[NV][kSteps];      // note length in steps
    int sinceSine = 1000;         // steps since the sine tone last started

    // ---- what the shared pattern logic (groove_core.h) needs to know about these voices
    // Hat and clank are evenly spaced (Euclidean) voices; everything else is drawn from the field.
    groove::Role role (int v) const { return (v == HAT || v == CLANK) ? groove::EUCLID : groove::ANCHOR; }
    float polyBias (int v) const { return v == CLANK ? 1.f : (v == HAT ? 0.5f : 0.f); }
    // The voices whose syncopation is steered toward the target (rule 4): the bass groove and snare.
    bool mainVoice (int v) const { return v == SINE || v == SNARE || v == SUB; }
    void copyCell (int v, int from, int to) { pitch[v][to] = pitch[v][from]; len[v][to] = len[v][from]; }
    // Called for every new hit: choose its pitch and length.
    void onHit (int v, int cell, const Macros& m) {
        // pitch: root on the downbeat, other scale degrees as complexity rises (natural minor with a flat second)
        static const int8_t deg[9] = {3, 3, 7, 7, 10, 5, -2, 1, 12};
        int semi = 0;
        if ((cell & 15) != 0 && rng.uni () < m.complexity * 0.85f) semi = deg[rng.next () % 9];
        if (v == CLANK) semi = (int)(rng.next () & 3);
        pitch[v][cell] = (int8_t)semi;
        // Length in steps: sparse patterns get longer notes. Growl notes are short; the swell and
        // the sine tone always last one beat.
        int l = m.density < 0.4f ? 3 + (int)(rng.next () % 5) : 2 + (int)(rng.next () % 4);
        if (v == GROWL) l = 1 + (int)(rng.next () % 4);
        if (v == SWELL || v == SINE) l = 4;
        len[v][cell] = (uint8_t)l;
    }

    // THE PROBABILITY FIELD: for each voice and step, how likely a hit is. The w tables are
    // hand-written weights per step; a "return" is a fixed anchor. d = Density, c = Complex.
    float target (int v, int s, const Macros& m) const {
        const int b = s & 15, bar = s >> 4;
        const float d = m.density, c = m.complexity;
        const bool odd = b & 1;
        const float tideMul = 1.f + 0.4f * m.evolve * std::sin (tide[v]);
        // Balance tilts the field between the drums and the bass voices.
        const float drumMul = lerp (1.25f, 0.6f, m.balance);
        const float bassMul = lerp (0.5f, 1.3f, m.balance);
        float p = 0.f;
        switch (v) {
        // Sine tone: always on the downbeat (in Sparse only every other bar); elsewhere by style.
        // Step 10 (the "and" of three) is the favourite second position.
        case SINE: {
            static const float w0[16] = {1, 0, 0, .25f, 0, 0, .3f, .15f, 0, 0, .7f, .45f, 0, 0, .2f, .1f};
            static const float w1[16] = {1, 0, 0, .5f, 0, 0, .35f, .3f, 0, .2f, .75f, .2f, 0, .3f, .15f, .1f};
            static const float w2[16] = {1, 0, 0, .2f, 0, 0, 1, .1f, 0, .15f, .25f, .4f, 0, 0, .3f, .15f};
            if (b == 0 && (m.style != 3 || bar == 0)) return 1.f;
            if (m.style == 2 && b == 6) return clamp01 (0.5f + d);
            if (m.style == 3) p = (b == 0 ? 0.4f + 0.6f * d : (b == 10 ? 0.3f : 0.06f) * d * (0.5f + c));
            else { const float* w = m.style == 0 ? w0 : (m.style == 1 ? w1 : w2); p = w[b] * (0.3f + 0.7f * d) * (b == 10 ? 1.f : (0.45f + c)); }
            return clamp01 (p * tideMul);
        }
        // Snare: beat three in Half, two and four in Broken, beat four in Lurch, rare in Sparse.
        case SNARE:
            switch (m.style) {
            case 0: if (b == 8) return clamp01 (0.5f + d);
                    p = c * (0.25f + 0.75f * d) * ((b == 7 || b == 13 || b == 15) ? 0.35f : (odd ? 0.08f : 0.02f)); break;
            case 1: if (b == 4 || b == 12) return clamp01 (0.4f + d);
                    p = c * (0.25f + 0.75f * d) * ((b == 7 || b == 9 || b == 15) ? 0.4f : (odd ? 0.08f : 0.02f)); break;
            case 2: if (b == 12) return clamp01 (0.5f + d);
                    p = (b == 4) ? 0.15f * c : c * (0.25f + 0.75f * d) * ((b == 11 || b == 15) ? 0.3f : 0.03f); break;
            default: if (b == 8) return bar == 1 ? clamp01 (0.5f + d) : 0.3f * d;
                    p = c * d * (b == 15 ? 0.2f : 0.02f); break;
            }
            return clamp01 (p * drumMul * tideMul);
        // Sub bass: strong on the downbeat, the rest follows a syncopated weight table.
        case SUB: {
            static const float w[16] = {.95f, 0, .1f, .35f, .05f, 0, .45f, .3f, .15f, .1f, .6f, .4f, .05f, .2f, .35f, .2f};
            if (b == 0) return clamp01 (0.75f + 0.4f * d);
            p = w[b] * 1.3f * (0.4f + 0.75f * d) * (0.55f + 0.8f * c) * (m.style == 3 ? 0.6f : 1.f);
            return clamp01 (p * bassMul * tideMul);
        }
        // Growl: answers the sub; grows with Complex.
        case GROWL: {
            static const float w[16] = {.3f, 0, 0, .2f, 0, 0, .3f, .1f, .25f, 0, .3f, .2f, 0, .15f, .25f, .1f};
            p = w[b] * (0.35f + 1.3f * c) * (0.35f + 0.8f * d) + ((b == 0 && bar == 1) ? 0.2f * c : 0.f);
            if (m.style == 3) p *= 0.6f;
            return clamp01 (p * bassMul * tideMul);
        }
        // Hat: off-beat 8ths first, 16ths only with Density and Complex.
        case HAT:
            p = !odd ? (0.08f + 0.6f * d) * (((b & 3) == 2) ? 1.f : 0.5f) : d * c * 0.55f;
            if (m.style == 3) p *= 0.5f;
            return clamp01 (p * drumMul * tideMul);
        // Clank: metallic hits; the table is read from a different start in bar B.
        case CLANK: {
            static const float w[16] = {.05f, .2f, .15f, .5f, .1f, .3f, .45f, .25f, .1f, .35f, .2f, .5f, .1f, .4f, .3f, .2f};
            p = w[(b + bar * 5) & 15] * c * (0.25f + 0.8f * d) * 0.8f;
            return clamp01 (p * drumMul * tideMul);
        }
        // Boom: a low impact, mostly on the first downbeat of the two-bar pattern.
        case BOOM:
            p = (b == 0) ? (bar == 0 ? 0.2f + 0.35f * d : 0.12f) : (b == 10 ? 0.12f * c : 0.f);
            return clamp01 (p * tideMul);
        case SWELL: {   // noise swell that ends on the backbeat
            int at = m.style == 0 ? 4 : (m.style == 2 ? 8 : -1);
            if (m.style == 1) p = (b == 0 || b == 8) ? 0.12f + 0.3f * c * (0.4f + d) : 0.f;
            else if (m.style == 3) p = (b == 4 && bar == 1) ? 0.2f + 0.4f * c : 0.f;
            else p = (b == at) ? 0.2f + 0.5f * c * (0.4f + d) : 0.f;
            return clamp01 (p * tideMul);
        }
        }
        return 0.f;
    }

    // Called once per 16th note. Reads every voice's cell for this step, applies Chaos, fills, accents,
    // swing and ratchets, and writes the resulting triggers to out[]. Returns how many were written.
    // A trigger's delay is in samples from the start of the step.
    int step (int stepInBar, const Macros& m, int stepSamples, Trigger* out, int maxOut) {
        int n = 0;
        advanceStep ();
        if (sinceSine < 1000) sinceSine++;
        // Swing: every second 16th is played late, by up to a third of a step.
        const int swingDelay = (stepInBar & 1) ? (int)(m.swing * 0.34f * stepSamples) : 0;
        auto push = [&] (int v, float vel, int delay, int pc, int l) { if (n < maxOut && vel > 0.02f) out[n++] = {v, std::min (1.f, vel), delay, pc, l}; };
        // Fills: the last bar of every 4-bar phrase ends in a fill whose length follows the Fill knob;
        // every second phrase (bars 8, 16, ...) gets a longer one. fillPos rises from 0 to 1 across the fill.
        const int phraseBar = barCount & 3;
        const bool bigPhrase = (barCount & 7) == 7;
        int fillLen = (phraseBar == 3) ? (int)std::lround (m.fill * (bigPhrase ? 14.f : 8.f)) : 0;
        const bool inFill = fillLen > 0 && stepInBar >= 16 - fillLen;
        const float fillPos = inFill ? (stepInBar - (16 - fillLen) + 1) / (float)fillLen : 0.f;
        const bool newPhrase = phraseBar == 0 && stepInBar == 0 && barCount > 0 && m.fill > 0.15f;

        for (int v = 0; v < NV; v++) {
            // st = strength of this voice on this step (0 = silent), s = the cell it came from.
            // t = how likely the style considers a hit here; above 0.9 it is an anchor that Chaos may not drop.
            int s; float st = cellAt (v, stepInBar, s);
            float t = role (v) == groove::ANCHOR ? target (v, s, m) : 0.4f;
            bool anchor = t > 0.9f;
            if (st > 0.f) { if (!anchor && rng.uni () < m.chaos * 0.35f && mayDeviate (m)) st = 0.f; }
            else if ((v == HAT || v == CLANK || v == SNARE) && rng.uni () < m.chaos * 0.5f * std::max (t, 0.1f) && mayDeviate (m)) st = 0.25f + 0.25f * rng.uni ();
            // Chaos has now either dropped a written hit or added a soft ghost note (both within the
            // per-bar budget of rule 10). Nothing to play: next voice.
            if (st <= 0.f) continue;
            if (v == SINE) { if (sinceSine < 4) continue; sinceSine = 0; }   // never retrigger inside its one beat
            if (inFill) {
                if ((v == SUB || v == GROWL) && bigPhrase && m.fill > 0.5f) continue;   // bass drops out before the big downbeat
                if (v == HAT && rng.uni () < 0.6f * m.fill) continue;
            }
            // Accent stretches (or flattens) the written velocities around 0.7; Chaos adds random variation.
            float vel = 0.7f + (st - 0.7f) * (0.35f + 1.3f * m.accent) + m.chaos * 0.25f * rng.bi ();
            vel *= 1.f + (accentAt (v) - 1.f) * (0.4f + 0.8f * m.accent);     // accent cycle
            int delay = swingDelay;
            // Chaos loosens the timing by up to 8 ms, but the two sub voices stay tight.
            if (v != SINE && v != SUB && m.chaos > 0.05f) delay += (int)(rng.uni () * m.chaos * 0.008f * sampleRate);
            int pc = pitch[v][s];
            if ((v == SUB || v == GROWL) && rng.uni () < m.chaos * 0.2f) pc = (rng.next () & 1) ? 12 : -2;   // passing octave or flat seventh
            push (v, vel, delay, pc, len[v][s]);
            if (int rc = ratchet (v, m))                                       // split into a burst of faster notes
                for (int k = 1; k <= rc; k++) push (v, vel * (1.f - 0.18f * k), delay + k * stepSamples / (rc + 1), pc, 1);
        }
        // The fill itself: snare or clank hits getting louder toward the bar line.
        if (inFill) {
            float pr = 0.4f + 0.5f * m.fill;
            if (rng.uni () < pr) {
                int v = (rng.uni () < 0.5f + 0.3f * fillPos) ? SNARE : CLANK;
                float vel = 0.35f + 0.6f * fillPos;
                push (v, vel, swingDelay, (int)(fillPos * 3.99f), 1);
                if (m.fill > 0.6f && fillPos > 0.7f) push (v, vel * 0.8f, stepSamples / 2, 3, 1);
            }
            if (m.complexity > 0.4f && rng.uni () < 0.3f * m.fill) push (GROWL, 0.5f + 0.4f * fillPos, 0, (int)(fillPos * 7.f), 1); // rising growl stutter
        }
        // A boom marks the start of a new phrase.
        if (newPhrase) { push (BOOM, 0.8f + 0.2f * m.fill, 0, 0, 1); }
        return n;
    }
};

// ---------------------------------------------------------------------------
// State variable filter (topology preserving form): low-pass, band-pass and high-pass at once.
struct SVF {
    float ic1 = 0, ic2 = 0, g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
    void set (float fc, float q, float sr) {
        fc = std::max (20.f, std::min (fc, sr * 0.45f));
        g = std::tan (3.14159265f * fc / sr); k = 1.f / q;
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline void tick (float x, float& lp, float& bp, float& hp) {
        float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
};

// Small dark reverb: four feedback delay lines with damping.
struct Reverb {
    // The four delay lengths are prime numbers (at 44.1 kHz) so their echoes do not pile up. Each line is low-pass
    // filtered (damp), which makes the tail dark. The feedback matrix subtracts half the sum of all
    // lines from each one (a Householder reflection), which keeps the energy from building up.
    static const int kMax = 8192;
    float buf[4][kMax]; int len[4] = {1499, 1913, 2281, 2687}; int pos = 0; float lp[4] = {0, 0, 0, 0};
    float fb = 0.8f, damp = 0.35f;
    Reverb () { memset (buf, 0, sizeof (buf)); }
    void setup (float sr, float space, float tone) {
        static const int base[4] = {1499, 1913, 2281, 2687};
        for (int i = 0; i < 4; i++) len[i] = std::min (kMax - 1, (int)(base[i] * sr / 44100.f));
        fb = 0.62f + 0.3f * space; damp = 0.12f + 0.3f * tone;
    }
    inline void tick (float in, float& l, float& r) {
        float y[4], sum = 0.f;
        for (int i = 0; i < 4; i++) { int rp = pos - len[i]; if (rp < 0) rp += kMax; lp[i] += damp * (buf[i][rp] - lp[i]); y[i] = lp[i]; sum += y[i]; }
        sum *= 0.5f;
        for (int i = 0; i < 4; i++) buf[i][pos] = in + fb * (y[i] - sum) + 1e-18f;   // tiny offset keeps the tail out of denormals
        if (++pos >= kMax) pos = 0;
        l = y[0] + y[2]; r = y[1] + y[3];
    }
};

// The sounds. trigger() starts a voice, tick() renders one sample of all of them.
class Synth {
public:
    float sr = 44100.f;
    Rng noise;
    float amp[NV] = {0}, ampK[NV] = {0}, vel[NV] = {0}, t[NV] = {0};
    bool on[NV] = {false};
    float tone = 0.35f, decay = 0.55f, drive = 0.55f, space = 0.35f, glide = 0.3f; float rootHz = 36.71f;
    // sine sub-tone: clean, fixed frequency, held for its gate
    float tPh = 0, tHz = 41.2f, tEnv = 0, tAtkK = 0.01f, tRelK = 0.99f; int tGate = 0;
    // snare
    float sPh1 = 0, sPh2 = 0, sNoise = 0, sNoiseK = 0, sHold = 0; int sHoldN = 0; SVF sBp;
    // sub
    float subPh = 0, subF = 36.7f, subTarget = 36.7f, subEnv = 0; int subGate = 0;
    // growl
    float gPh1 = 0, gPh2 = 0, gPh3 = 0, gF = 73.4f, gTarget = 73.4f, gEnv = 0, gFiltEnv = 0, gFiltK = 0, gLfo = 0, gDc = 0; int gGate = 0; SVF gLp;
    // hat
    SVF hBp;
    // clank
    float cPhC = 0, cPhM = 0, cF = 311;
    // boom
    float bPh = 0, bPe = 0, bPitchK = 0;
    // swell
    SVF wBp; int wLen = 1; float wCut = 0;
    Reverb verb;
    float cleanOut = 0.f;      // the sine tone, kept out of all distortion
    float glideK = 0.01f, subRelK = 0.999f, gRelK = 0.999f, wCutK = 0.99f;

    void setSampleRate (float s) { sr = s; setCharacter (tone, decay, drive, space, glide, 2, true); }

    // Recompute what depends on the knobs. The sine frequency and the root note are cheap and are
    // updated every call; the filter and envelope coefficients only when their knobs moved.
    void setCharacter (float tn, float dc, float dr, float sp, float gl, int root, bool force = false, float sineFreq = -1.f) {
        if (sineFreq > 0.f) tHz += (sineFreq - tHz) * 0.2f;      // smoothed so turning the knob glides
        // 32.703 Hz is C1; Root moves it up by semitones.
        rootHz = 32.703f * std::pow (2.f, (root % 12) / 12.f);
        drive = dr;
        if (!force && std::fabs (tn - tone) < 0.004f && std::fabs (dc - decay) < 0.004f && std::fabs (sp - space) < 0.004f && std::fabs (gl - glide) < 0.004f) return;
        tone = tn; decay = dc; space = sp; glide = gl;
        sBp.set (1100.f + 1800.f * tone, 0.7f, sr);
        hBp.set (3500.f + 5000.f * tone, 3.0f, sr);
        verb.setup (sr, space, tone);
        // Glide time from 3 ms to about 220 ms.
        glideK = 1.f - std::exp (-1.f / ((0.003f + 0.22f * glide * glide) * sr));
        tAtkK = 1.f - decK (0.004f); tRelK = decK (0.012f);
        subRelK = decK (0.06f + 0.1f * decay); gRelK = decK (0.05f + 0.08f * decay); wCutK = decK (0.012f);
    }
    inline float decK (float seconds) const { return std::exp (-1.f / (std::max (0.0005f, seconds) * sr)); }
    // Frequency of a note the given number of semitones above the root.
    inline float semiHz (int semi) const { return rootHz * std::pow (2.f, semi / 12.f); }

    // Start a voice. lenSamples is how long a held voice (sine, sub, growl, swell) stays open.
    void trigger (int v, float velocity, int pitchVar, int lenSamples) {
        const float d = 0.35f + 1.3f * decay;
        vel[v] = velocity; t[v] = 0; on[v] = true;
        switch (v) {
        case SINE: tGate = std::max (1, lenSamples); break;   // phase keeps running, so a retrigger never clicks
        case SNARE: amp[v] = 1.f; sPh1 = sPh2 = 0; ampK[v] = decK (0.07f * d); sNoise = 1.f; sNoiseK = decK (0.13f * d + 0.03f * velocity); break;
        case SUB: {
            float f = semiHz (pitchVar);
            while (f > rootHz * 2.01f) f *= 0.5f;                 // keep the sub inside one octave above the root
            while (f < rootHz * 0.85f) f *= 2.f;
            if (subEnv < 0.05f) subF = f;                          // fresh note: jump; overlapping note: glide
            subTarget = f; subGate = std::max (1, lenSamples); } break;
        case GROWL: {
            float f = semiHz (pitchVar) * 2.f;
            while (f > rootHz * 4.01f) f *= 0.5f;
            if (gEnv < 0.05f) gF = f;
            gTarget = f; gGate = std::max (1, lenSamples); gFiltEnv = 1.f; gFiltK = decK (0.09f + 0.25f * decay); } break;
        case HAT: amp[v] = 1.f; ampK[v] = decK (0.028f * d * (0.6f + 0.6f * velocity)); break;
        case CLANK: { static const float f[4] = {185.f, 233.f, 311.f, 415.f};
            amp[v] = 1.f; cF = f[pitchVar & 3] * (0.75f + 0.5f * tone); cPhC = cPhM = 0; ampK[v] = decK (0.11f * d); } break;
        case BOOM: amp[v] = 1.f; bPh = 0; bPe = 1.f; bPitchK = decK (0.11f); ampK[v] = decK (0.75f * d + 0.2f); break;
        case SWELL: amp[v] = 0.f; wLen = std::max (64, lenSamples); wCut = 1.f; break;
        }
    }

    inline void tick (const float* level, float& l, float& r) {
        const float dt = 1.f / sr, twoPi = 6.2831853f;
        // One distortion amount for all voices, so the Drive knob roughens the whole kit together.
        const float dg = 1.f + 7.f * drive * drive;           // shared distortion gain
        float n = noise.bi ();
        float send = 0.f, lp, bp, hp;
        float duck = 1.f - 0.8f * tEnv;                          // the sine tone owns the low end while it sounds
        float clean = 0.f;
        // Sine tone: a plain sine with a 4 ms attack and 12 ms release, held for its gate.
        if (on[SINE]) {
            tPh += tHz * dt; if (tPh >= 1.f) tPh -= 1.f;
            if (tGate > 0) { tGate--; tEnv += (1.f - tEnv) * tAtkK; } else tEnv *= tRelK;
            clean = std::sin (twoPi * tPh) * tEnv * vel[SINE] * level[SINE] * 0.62f;
            if (tGate <= 0 && tEnv < 0.0008f) { on[SINE] = false; tEnv = 0.f; }
        }
        cleanOut = clean;
        // Snare: two sine partials that drop in pitch, plus filtered noise, driven into tanh.
        if (on[SNARE]) {
            float drop = 1.f + 0.6f * std::exp (-t[SNARE] * 70.f);
            sPh1 += (150.f + 40.f * tone) * drop * dt; if (sPh1 >= 1.f) sPh1 -= 1.f;
            sPh2 += (243.f + 60.f * tone) * drop * dt; if (sPh2 >= 1.f) sPh2 -= 1.f;
            float body = (std::sin (twoPi * sPh1) + 0.5f * std::sin (twoPi * sPh2)) * amp[SNARE] * 0.6f;
            sBp.tick (n, lp, bp, hp);
            float x = std::tanh ((body + (bp * 1.4f + hp * 0.35f) * sNoise) * (1.f + dg * 0.8f));
            // sample-and-hold grit that grows with drive
            int holdLen = 1 + (int)(drive * drive * 9.f);
            if (++sHoldN >= holdLen) { sHoldN = 0; sHold = x; }
            x = sHold * vel[SNARE] * level[SNARE] * 0.75f;
            l += x; r += x; send += x * 0.55f;
            amp[SNARE] *= ampK[SNARE]; sNoise *= sNoiseK; t[SNARE] += dt;
            if (sNoise < 0.0008f && amp[SNARE] < 0.0008f) on[SNARE] = false;
        }
        // Sub bass: a sine with a trace of second harmonic, gliding to its target pitch.
        if (on[SUB]) {
            subF += (subTarget - subF) * glideK;
            subPh += subF * dt; if (subPh >= 1.f) subPh -= 1.f;
            if (subGate > 0) { subGate--; subEnv += (1.f - subEnv) * 0.004f * (44100.f / sr) * 2.f; } else subEnv *= subRelK;
            float s1 = std::sin (twoPi * subPh);
            float x = std::tanh ((s1 + 0.08f * std::sin (2.f * twoPi * subPh)) * (1.f + dg * 0.2f)) * subEnv * vel[SUB] * level[SUB] * duck * 0.95f;
            l += x; r += x;
            if (subGate <= 0 && subEnv < 0.0008f) { on[SUB] = false; subEnv = 0.f; }
        }
        // Growl: two detuned saws and a square an octave below, through a resonant low-pass whose
        // cutoff falls after each note, then into a biased (asymmetric) saturator.
        if (on[GROWL]) {
            gF += (gTarget - gF) * glideK;
            gLfo += 0.37f * dt; if (gLfo >= 1.f) gLfo -= 1.f;
            float det = 0.006f + 0.004f * std::sin (twoPi * gLfo);
            gPh1 += gF * (1.f + det) * dt; if (gPh1 >= 1.f) gPh1 -= 1.f;
            gPh2 += gF * (1.f - det) * dt; if (gPh2 >= 1.f) gPh2 -= 1.f;
            gPh3 += gF * 0.5f * dt; if (gPh3 >= 1.f) gPh3 -= 1.f;
            float osc = (2.f * gPh1 - 1.f) + (2.f * gPh2 - 1.f) + (gPh3 < 0.5f ? 0.7f : -0.7f);
            if (gGate > 0) { gGate--; gEnv += (1.f - gEnv) * 0.01f * (44100.f / sr); } else gEnv *= gRelK;
            if (((int)(t[GROWL] * sr) & 15) == 0) gLp.set (70.f + 350.f * tone + gFiltEnv * (350.f + 2200.f * tone), 2.2f, sr);
            gFiltEnv *= gFiltK;
            gLp.tick (osc * 0.4f, lp, bp, hp);
            float x = std::tanh ((lp + 0.25f * bp + 0.18f) * (1.5f + dg * 1.6f));      // biased: asymmetric, rough edges
            // The bias adds a constant offset; this slow follower removes it again.
            gDc += 0.002f * (x - gDc); x -= gDc;
            x *= gEnv * vel[GROWL] * level[GROWL] * (0.4f + 0.6f * duck) * 0.6f;
            l += x * 1.05f; r += x * 0.95f; send += x * 0.12f;
            t[GROWL] += dt;
            if (gGate <= 0 && gEnv < 0.0008f) { on[GROWL] = false; gEnv = 0.f; }
        }
        // Hat: band-passed noise, saturated.
        if (on[HAT]) {
            hBp.tick (n, lp, bp, hp);
            float x = std::tanh (bp * (1.f + dg * 0.3f)) * amp[HAT] * vel[HAT] * level[HAT] * 0.8f;
            l += x * 0.75f; r += x * 1.05f; send += x * 0.25f;
            amp[HAT] *= ampK[HAT]; if (amp[HAT] < 0.0008f) on[HAT] = false;
        }
        // Clank: FM with a carrier-to-modulator ratio of 1 : 1.414, which gives inharmonic, metallic
        // partials. The modulation depth falls with the envelope.
        if (on[CLANK]) {
            cPhM += cF * 1.414f * dt; if (cPhM >= 1.f) cPhM -= 1.f;
            cPhC += cF * dt; if (cPhC >= 1.f) cPhC -= 1.f;
            float x = std::sin (twoPi * cPhC + (1.5f + 3.f * amp[CLANK]) * std::sin (twoPi * cPhM));
            x = std::tanh (x * (1.f + dg * 0.6f)) * amp[CLANK] * vel[CLANK] * level[CLANK] * 0.55f;
            l += x * 1.05f; r += x * 0.8f; send += x * 0.6f;
            amp[CLANK] *= ampK[CLANK]; if (amp[CLANK] < 0.0008f) on[CLANK] = false;
        }
        // Boom: a sine falling from well above the root to just below it, long decay.
        if (on[BOOM]) {
            float f = (rootHz * 0.95f) + (rootHz * 2.4f) * bPe; bPe *= bPitchK;
            bPh += f * dt; if (bPh >= 1.f) bPh -= 1.f;
            float x = std::tanh (std::sin (twoPi * bPh) * amp[BOOM] * (1.5f + dg)) * vel[BOOM] * level[BOOM] * 0.8f;
            l += x; r += x;
            amp[BOOM] *= ampK[BOOM]; if (amp[BOOM] < 0.0008f) on[BOOM] = false;
        }
        // Swell: noise that rises (quadratically) while its band-pass opens, then is cut.
        if (on[SWELL]) {
            float ph = t[SWELL] * sr / wLen;            // 0..1 across the swell
            float env;
            if (ph < 1.f) { env = ph * ph; if (((int)(t[SWELL] * sr) & 31) == 0) wBp.set (300.f + (1500.f + 5000.f * tone) * ph * ph, 1.5f, sr); }
            else { wCut *= wCutK; env = wCut; if (wCut < 0.001f) on[SWELL] = false; }
            wBp.tick (n, lp, bp, hp);
            float x = std::tanh (bp * (1.f + dg * 0.4f)) * env * vel[SWELL] * level[SWELL] * 0.8f;
            l += x * 0.9f; r += x * 1.0f; send += x * 0.3f;
            t[SWELL] += dt;
        }
        // Reverb: fed by the send amounts of the voices above; Space sets its level.
        float wl, wr; verb.tick (send, wl, wr);
        float wet = space * space * 1.3f;
        l += wl * wet; r += wr * wet;
    }
};

// ---------------------------------------------------------------------------
// Ties everything together: follows the host's clock, asks the Generator for triggers on every
// 16th note, and renders the Synth sample by sample.
class Engine {
public:
    Macros m;
    Generator gen;
    Synth synth;
    double sr = 44100.0;
    // ppq = musical position in quarter notes, as hosts report it. freePpq is our own position when
    // Clock = Free; expectedPpq is where the next block should start if the host plays on linearly.
    double freePpq = 0.0, expectedPpq = -1e9;
    long long lastStep = -1;
    int stepsSinceEvolve = 0;
    bool wasPlaying = false;
    static const int kQ = 96;
    Trigger q[kQ]; int qn = 0;
    int stepSamplesNow = 5512;
    SVF lowCutL, lowCutR;

    // transparent below 0.75, rounds off only the peaks above it
    // Final peak limiter.
    static inline float safety (float x) { float a = std::fabs (x); if (a < 0.75f) return x; float y = 0.75f + 0.25f * std::tanh ((a - 0.75f) * 4.f); return x < 0.f ? -y : y; }
    void setSampleRate (double s) { sr = s; synth.setSampleRate ((float)s); gen.sampleRate = (float)s; }
    void reset () { qn = 0; lastStep = -1; stepsSinceEvolve = 0; expectedPpq = -1e9; freePpq = 0; wasPlaying = false; }
    // A MIDI note queues a trigger directly, so the pads can play the voices.
    void noteOn (int note, float velocity, int offset) {   // C1..G1 play the eight voices by hand
        int v = note - 36;
        if (v >= 0 && v < NV && qn < kQ) q[qn++] = {v, velocity, offset, 0, v == SINE ? 4 : 2};
    }

    // Render n samples. hostPlaying / hostPpq / tempo / time signature come from the host.
    void process (float* outL, float* outR, int n, bool hostPlaying, double hostPpq, double tempo, int tsNum = 4, int tsDen = 4) {
        if (tempo < 20.0 || tempo > 400.0) tempo = 120.0;
        // How much musical time one sample covers, and how many samples one 16th note lasts.
        const double ppqPerSample = tempo / (60.0 * sr);
        const int stepSamples = (int)(0.25 / ppqPerSample);
        stepSamplesNow = stepSamples;
        bool playing = hostPlaying || m.freeRun;
        double ppq = hostPlaying ? hostPpq : freePpq;
        int stepsPerBar = (tsDen > 0) ? (tsNum * 16) / tsDen : 16;
        if (stepsPerBar < 1 || stepsPerBar > 64) stepsPerBar = 16;
        // First call: build the first pattern.
        if (!gen.inited) gen.regenerate (m);
        // Transport just started: forget the last step so the first one is played.
        if (playing && !wasPlaying) { lastStep = -1; stepsSinceEvolve = 0; expectedPpq = -1e9; if (!hostPlaying) freePpq = ppq = 0.0; }
        wasPlaying = playing;
        synth.setCharacter (m.tone, m.decay, m.drive, m.space, m.glide, m.root, false, m.sineHz);
        lowCutL.set (110.f, 0.707f, (float)sr); lowCutR.set (110.f, 0.707f, (float)sr);
        const float bassAmt = clamp01 (m.bass);

        if (playing && ppq >= -1e-9) {
            // The position is not where the previous block ended: the host looped or jumped. Forget the
            // last step so that the step at the new position is played even if it has the same number.
            if (std::fabs (ppq - expectedPpq) > 0.01) lastStep = -1;
            const double end = ppq + n * ppqPerSample;
            // Walk over every 16th-note boundary that falls inside this block (usually none or one).
            long long sIdx = (long long)std::ceil (ppq * 4.0 - 1e-7);
            while (sIdx * 0.25 < end - 1e-9) {
                if (sIdx != lastStep) {
                    // Sample offset of that boundary inside the block.
                    int off = (int)((sIdx * 0.25 - ppq) / ppqPerSample);
                    if (off < 0) off = 0;
                    if (off >= n) off = n - 1;
                    int inBar = (int)(sIdx % stepsPerBar);
                    stepsSinceEvolve++;
                    // Downbeat: let the pattern evolve. Maschine loops short patterns, so the same downbeat
                    // position comes round again and again; counting our own bars keeps evolution going. The guard
                    // stops a double count when a loop jump lands on a downbeat right after one.
                    if (inBar == 0 && stepsSinceEvolve > stepsPerBar / 2) { gen.evolveBar (m); stepsSinceEvolve = 0; }
                    // Every beat: adapt the pattern to knobs that were turned.
                    if ((inBar & 3) == 0) gen.followMacros (m);
                    Trigger tr[24];
                    int c = gen.step (inBar & 15, m, stepSamples, tr, 24);
                    // Queue the triggers; their delay now counts from the start of this block.
                    for (int i = 0; i < c && qn < kQ; i++) { tr[i].delay += off; q[qn++] = tr[i]; }
                    lastStep = sIdx;
                }
                sIdx++;
            }
            expectedPpq = end;
            if (!hostPlaying) freePpq = end;
        } else expectedPpq = -1e9;

        // Master saturation amount; norm keeps the peak level the same at any Drive setting.
        const float drive = 1.f + 3.5f * m.drive * m.drive;
        const float norm = 1.f / std::tanh (drive * 0.9f);
        const float vol = m.volume * m.volume * 1.4f;
        for (int i = 0; i < n; i++) {
            // Start every queued trigger whose delay has run out; count down the others.
            // Removing swaps in the last entry, so k is only advanced when nothing was removed.
            for (int k = 0; k < qn;) {
                if (q[k].delay <= 0) {
                    // bass notes ring a little short of their step length so repeated notes re-articulate
                    int lenSmp = q[k].voice == SINE ? 4 * stepSamplesNow                    // exactly one beat
                                                    : (int)(q[k].len * stepSamplesNow * 0.92f);
                    synth.trigger (q[k].voice, q[k].vel, q[k].pitch, lenSmp); q[k] = q[--qn];
                } else { q[k].delay--; k++; }
            }
            float l = 0.f, r = 0.f;
            synth.tick (m.level, l, r);
            // slightly asymmetric master saturation for everything except the sine tone, which stays clean
            l = (std::tanh ((l + 0.04f) * drive * 0.9f) - std::tanh (0.036f * drive)) * norm * 0.8f + synth.cleanOut;
            r = (std::tanh ((r + 0.04f) * drive * 0.9f) - std::tanh (0.036f * drive)) * norm * 0.8f + synth.cleanOut;
            {   // Bass: blend towards a 12 dB/oct high-pass at 110 Hz (at 100 % the signal passes untouched)
                float lp, bp, hpL, hpR;
                lowCutL.tick (l, lp, bp, hpL); lowCutR.tick (r, lp, bp, hpR);
                l = bassAmt * l + (1.f - bassAmt) * hpL; r = bassAmt * r + (1.f - bassAmt) * hpR;
            }
            l = safety (l) * vol; r = safety (r) * vol;
            outL[i] = l; outR[i] = r;
        }
    }
};

} // namespace
