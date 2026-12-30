// Storing - evolving glitch percussion engine (header only, no dependencies)
// Same macro-steered pattern logic as Slagwerk and Lood (groove_core.h), with eight synthesized
// glitch voices: single-sample ticks, crackle, gated hiss, digital bit noise, CD skipping,
// a cable being plugged in, jumping data noise and zipper bursts. No kick, no snare, nothing tuned.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include "groove_core.h"

namespace storing {

// The voices, in the order of the levels page and of MIDI notes 36..43. NV = number of voices.
enum Voice { TICK = 0, CRACKLE, HISS, BITS, SKIP, PLUG, DATA, ZIP, NV };
static const int kSteps = 32;
static const int kNumStyles = 4;   // 0 Grid, 1 Broken, 2 Sparse, 3 Swarm

// Everything the knobs control, as plain values (0..1 unless noted).
struct Macros {
    float density = 0.5f, complexity = 0.5f, evolve = 0.35f, chaos = 0.2f, fill = 0.4f, swing = 0.0f;
    float balance = 0.5f;     // small clicks <-> big events
    int   style = 0;
    float accent = 0.6f;
    float tone = 0.5f;        // dull <-> bright
    float decay = 0.5f;       // length of every event
    float crush = 0.0f;       // sample-rate and bit reduction on the whole output
    float width = 0.6f;       // random stereo position per hit
    float volume = 0.7f;
    int   seed = 1;
    bool  freeRun = false;
    float level[NV] = {0.7f, 0.6f, 0.5f, 0.55f, 0.7f, 0.6f, 0.5f, 0.6f};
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

// One event to play: which voice, how loud (0..1), how many samples from now, which variant (0..3).
struct Trigger { int voice; float vel; int delay; int pitch; };

// The pattern generator. The rules live in groove::Core; this class adds the kit-specific parts.
class Generator : public groove::Core<Generator, NV, Macros> {
public:
    uint8_t pitch[NV][kSteps];    // sound variant per cell

    // Tick, crackle and hiss are evenly spaced (Euclidean) voices: they form the pulse. The larger
    // events are drawn from the probability field.
    groove::Role role (int v) const { return (v == TICK || v == CRACKLE || v == HISS) ? groove::EUCLID : groove::ANCHOR; }
    float polyBias (int v) const { return v == TICK ? 1.f : (v == CRACKLE ? 0.6f : (v == HISS ? 0.35f : 0.f)); }
    // Bits and Data take the role a snare and a syncopated drum would have: their syncopation is
    // steered toward the target (rule 4).
    bool mainVoice (int v) const { return v == BITS || v == DATA; }
    void onHit (int v, int cell, const Macros&) { pitch[v][cell] = (uint8_t)(rng.next () & 3); }
    void copyCell (int v, int from, int to) { pitch[v][to] = pitch[v][from]; }

    // THE PROBABILITY FIELD: for each voice and step, how likely an event is, per style
    // (st: 0 Grid, 1 Broken, 2 Sparse, 3 Swarm). d = Density, c = Complex.
    float target (int v, int s, const Macros& m) const {
        const int b = s & 15, bar = s >> 4;
        const float d = m.density, c = m.complexity;
        const bool odd = b & 1, quarter = (b & 3) == 0, off8 = (b & 3) == 2;
        const float tideMul = 1.f + 0.4f * m.evolve * std::sin (tide[v]);
        // Balance tilts the field between the small clicks and the big events.
        const float smallMul = lerp (1.3f, 0.5f, m.balance);
        const float bigMul = lerp (0.5f, 1.3f, m.balance);
        const int st = m.style;
        float p = 0.f;
        switch (v) {
        // Tick: on the beats and off-beats in Grid, on the 16ths between in Broken, everywhere in Swarm.
        case TICK:
            if (st == 0) p = quarter ? 0.5f + d : (off8 ? 0.3f + 0.8f * d : d * (0.3f + c));
            else if (st == 1) p = odd ? d * (0.4f + c) : 0.25f + 0.7f * d;
            else if (st == 2) p = (0.15f + 0.5f * d) * (odd ? c : 0.8f);
            else p = 0.4f + 0.8f * d;
            return clamp01 (p * smallMul * tideMul);
        case CRACKLE: {
            static const float w[16] = {.1f, .3f, .15f, .5f, .1f, .35f, .45f, .25f, .1f, .4f, .2f, .5f, .15f, .4f, .3f, .2f};
            p = w[(b + bar * 5) & 15] * (0.3f + c) * (0.3f + 0.9f * d) * (st == 3 ? 1.5f : (st == 2 ? 0.5f : 1.f));
            return clamp01 (p * smallMul * tideMul);
        }
        case HISS:
            p = off8 ? 0.35f + 0.8f * d : (odd ? d * c * 0.8f : d * 0.25f);
            if (st == 2) p *= 0.5f;
            return clamp01 (p * tideMul);
        // Bits: sits where a snare would (steps 4 and 12 in Grid, beat three in Sparse).
        case BITS:
            if (st == 0) { if (b == 4 || b == 12) return clamp01 (0.3f + d * 1.1f); p = c * (0.2f + 0.8f * d) * ((b == 7 || b == 10 || b == 15) ? 0.45f : (odd ? 0.12f : 0.04f)); }
            else if (st == 1) { static const float w[16] = {0, 0, .2f, .5f, 0, .3f, .7f, 0, .1f, .5f, 0, .6f, .2f, 0, .4f, .3f}; p = w[b] * (0.4f + 0.8f * d) * (0.5f + 0.5f * c); }
            else if (st == 2) { if (b == 8) return clamp01 (0.4f + d); p = c * d * (odd ? 0.1f : 0.03f); }
            else p = c * (0.2f + 0.6f * d) * (odd ? 0.5f : 0.2f);
            return clamp01 (p * bigMul * tideMul);
        // Skip: rare, and preferably late in the second bar, so it has material to repeat.
        case SKIP:
            if (st == 0) p = (b == 14 && bar == 1) ? 0.35f + 0.5f * d : ((b == 6 || b == 11) ? 0.36f * c * d : 0.02f * c);
            else if (st == 1) p = (b == 3 || b == 10) ? (0.2f + 0.5f * d) * (0.4f + c) : 0.03f * c;
            else if (st == 2) p = (b == 0 && bar == 1) ? 0.2f + 0.5f * d : 0.02f * c;
            else p = 0.1f * d * (0.5f + c);
            return clamp01 (p * bigMul * tideMul);
        // Plug: very rare inside the pattern (a new phrase adds its own, see step()).
        case PLUG:
            if (st == 2) p = (b == 8 && bar == 0) ? 0.2f + 0.3f * d : 0.01f * c;
            else p = (b == 8 && bar == 1) ? 0.15f + 0.3f * d : 0.015f * c * d;
            return clamp01 (p * bigMul * tideMul);
        case DATA:
            if (st == 0) p = (b == 2 || b == 9) ? (0.2f + 0.7f * d) * (0.4f + 0.6f * c) : c * d * (odd ? 0.2f : 0.06f);
            else if (st == 1) { static const float w[16] = {.1f, .4f, 0, 0, .3f, 0, 0, .5f, .2f, 0, .3f, 0, .5f, .3f, 0, .2f}; p = w[b] * (0.3f + 0.8f * d) * (0.4f + 0.6f * c); }
            else if (st == 2) p = (b == 5 || b == 13) ? 0.1f + 0.3f * d : 0.03f * c;
            else p = c * (0.2f + 0.5f * d) * 0.5f;
            return clamp01 (p * bigMul * tideMul);
        // Zip: just before the beat (steps 7 and 15), as a pickup.
        case ZIP:
            p = (b == 7 || b == 15) ? (0.15f + 0.5f * d) * (0.3f + 0.7f * c) : 0.04f * c * d;
            if (st == 3) p *= 2.f;
            return clamp01 (p * smallMul * tideMul);
        }
        return 0.f;
    }

    // Called once per 16th note. Reads every voice's cell for this step, applies Chaos, fills, accents,
    // swing and ratchets, and writes the resulting triggers to out[]. Returns how many were written.
    // A trigger's delay is in samples from the start of the step.
    int step (int stepInBar, const Macros& m, int stepSamples, Trigger* out, int maxOut) {
        int n = 0;
        advanceStep ();
        // Swing: every second 16th is played late, by up to a third of a step.
        const int swingDelay = (stepInBar & 1) ? (int)(m.swing * 0.34f * stepSamples) : 0;
        auto push = [&] (int v, float vel, int delay, int pc) {
            if (n < maxOut && vel > 0.02f) out[n++] = {v, std::min (1.f, vel), delay, pc};
        };
        // Fills: the last bar of every 4-bar phrase ends in a fill whose length follows the Fill knob;
        // every second phrase (bars 8, 16, ...) gets a longer one. fillPos rises from 0 to 1 across the fill.
        const int phraseBar = barCount & 3;
        const bool bigPhrase = (barCount & 7) == 7;
        int fillLen = (phraseBar == 3) ? (int)std::lround (m.fill * (bigPhrase ? 14.f : 8.f)) : 0;
        const bool inFill = fillLen > 0 && stepInBar >= 16 - fillLen;
        const float fillPos = inFill ? (stepInBar - (16 - fillLen) + 1) / (float)fillLen : 0.f;
        const bool newPhrase = phraseBar == 0 && stepInBar == 0 && barCount > 0 && m.fill > 0.15f;

        const float acc = m.accent;
        for (int v = 0; v < NV; v++) {
            // st = strength of this voice on this step (0 = silent), s = the cell it came from.
            // t = how likely the style considers a hit here; above 0.9 it is an anchor that Chaos may not drop.
            int s; float st = cellAt (v, stepInBar, s);
            float t = role (v) == groove::ANCHOR ? target (v, s, m) : 0.4f;
            bool anchor = t > 0.9f;
            if (st > 0.f) {
                if (!anchor && rng.uni () < m.chaos * 0.35f && mayDeviate (m)) st = 0.f;
            } else if (v != SKIP && v != PLUG && rng.uni () < m.chaos * 0.14f * std::max (t, 0.12f) * 4.f && mayDeviate (m)) {
                st = 0.2f + 0.25f * rng.uni ();
            }
            // Chaos has now either dropped a written hit or added a soft ghost note (both within the
            // per-bar budget of rule 10). Nothing to play: next voice.
            if (st <= 0.f) continue;
            if (inFill && (v == HISS || v == CRACKLE) && rng.uni () < 0.6f * m.fill) continue;
            // Accent stretches (or flattens) the written velocities around 0.7; Chaos adds random variation.
            float vel = 0.7f + (st - 0.7f) * (0.35f + 1.3f * acc);
            vel += m.chaos * 0.25f * rng.bi ();
            vel *= 1.f + (accentAt (v) - 1.f) * (0.4f + 0.8f * acc);
            int delay = swingDelay;
            if (m.chaos > 0.05f) delay += (int)(rng.uni () * m.chaos * 0.006f * sampleRate);
            int pc = pitch[v][s];
            if (rng.uni () < m.chaos * 0.5f) pc = (int)(rng.next () & 3);      // chaos also swaps the sound variant
            push (v, vel, delay, pc);
            if (int rc = ratchet (v, m))
                for (int k = 1; k <= rc; k++) push (v, vel * (1.f - 0.18f * k), delay + k * stepSamples / (rc + 1), pc);
        }
        // The fill itself, getting louder toward the bar line.
        if (inFill) {   // fills: ticks building into bursts of bit noise
            float pr = 0.45f + 0.5f * m.fill;
            if (rng.uni () < pr) {
                int v = fillPos > 0.5f ? BITS : TICK;
                float vel = 0.35f + 0.6f * fillPos;
                push (v, vel, swingDelay, (int)(fillPos * 3.99f));
                if (m.fill > 0.6f && fillPos > 0.7f) push (v, vel * 0.8f, stepSamples / 2, 3);
            }
            if (m.complexity > 0.5f && rng.uni () < 0.3f * m.fill) push (ZIP, 0.5f + 0.4f * fillPos, stepSamples / 2, (int)(rng.next () & 3));
        }
        if (newPhrase) push (PLUG, 0.8f + 0.2f * m.fill, 0, (int)(rng.next () & 3));   // a new phrase starts with a cable going in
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

// The sounds. None has a tuned oscillator: they are made of single pulses, random pops, gated
// noise and repeated fragments, with hard edges instead of smooth envelopes. trigger() starts a
// voice and picks its variant, tick() renders one sample of all of them.
class Synth {
public:
    float sr = 44100.f;
    // noise = the audio noise source; rnd = random choices (pan, rates, timing of pops).
    Rng noise, rnd;
    // t = seconds since the trigger, dur = how long the event lasts, panL/panR = its stereo gains.
    float vel[NV] = {0}, t[NV] = {0}, dur[NV] = {0}, panL[NV], panR[NV];
    bool on[NV] = {false};
    float tone = 0.5f, decay = 0.5f, width = 0.6f;
    int stepSamples = 5512;
    // tick
    int tkN = 0, tkLen = 1; float tkSign = 1.f;
    // crackle
    float crRate = 400.f, crImp = 0.f, crK = 0.5f;
    // hiss
    SVF hsHp;
    // bits
    float btHold = 0.f, btPh = 0.f, btRate = 2000.f, btSweep = 1.f; int btBits = 1;
    // skip: repeats a fragment of what the plug-in itself just played
    // hist is a ring buffer of the last 16384 samples the other voices produced (about 0.37 s at
    // 44.1 kHz); kHist is a power of two so "& (kHist - 1)" wraps the index. frag holds the fragment
    // that is being repeated.
    static const int kHist = 16384, kFrag = 8192;
    float hist[kHist]; int hw = 0;
    float frag[kFrag]; int fgLen = 1, fgPos = 0, fgOff = 0;
    // plug
    float plPh = 0.f, plPop = 0.f, plPopK = 0.99f, plGate = 0.f; int plNext = 0;
    // data
    SVF dtBp; int dtNext = 0; float dtAmp = 1.f;
    // zip
    float zpImp = 0.f, zpNextT = 0.f, zpA = 0.02f, zpB = 0.0015f, zpSign = 1.f; bool zpAlt = false;

    Synth () { for (int v = 0; v < NV; v++) panL[v] = panR[v] = 1.f; memset (hist, 0, sizeof (hist)); memset (frag, 0, sizeof (frag)); rnd.seed (0xC0FFEEu); }
    void setSampleRate (float s) { sr = s; hsHp.set (3000.f + 6000.f * tone, 0.9f, sr); plPopK = std::exp (-1.f / (0.004f * sr)); }
    void setCharacter (float tn, float dc, float wd, int stepSmp) {
        if (std::fabs (tn - tone) > 0.004f) { tone = tn; hsHp.set (3000.f + 6000.f * tone, 0.9f, sr); }
        decay = dc; width = wd; stepSamples = stepSmp;
    }

    // Start a voice. Each hit gets its own stereo position: a fixed home per voice plus a random
    // offset, both scaled by Width.
    void trigger (int v, float velocity, int var) {
        static const float basePan[NV] = {0.25f, -0.3f, 0.35f, -0.1f, 0.f, 0.f, 0.2f, -0.35f};
        float p = (basePan[v] + rnd.bi () * 0.9f) * width;
        p = p < -1.f ? -1.f : (p > 1.f ? 1.f : p);
        panL[v] = std::min (1.f, 1.f - p); panR[v] = std::min (1.f, 1.f + p);
        vel[v] = velocity; t[v] = 0.f; on[v] = true; var &= 3;
        const float d = 0.4f + 1.2f * decay;   // 0.4..1.6
        switch (v) {
        case TICK:   // a pulse of one to a few samples, alternating polarity
            tkLen = std::max (1, (int)std::lround ((1 + var) * (1.6f - 1.2f * tone) * sr / 44100.f)); tkN = 0; tkSign = -tkSign; break;
        case CRACKLE:
            dur[v] = 0.05f * d * (1.f + 0.5f * var); crRate = 180.f + 320.f * var + 500.f * rnd.uni (); crK = 0.75f - 0.45f * tone;
            crImp = rnd.uni () < 0.5f ? 1.3f : -1.3f; break;
        case HISS:
            dur[v] = 0.016f * d * (1 + var); break;
        case BITS:
            dur[v] = 0.03f * d * (1.f + 0.6f * var); btRate = 300.f * std::pow (2.f, rnd.uni () * 4.3f) * (0.6f + 0.8f * tone);
            btSweep = 0.985f + 0.03f * rnd.uni (); btBits = var < 2 ? 1 : 2; btPh = 1.f; break;
        case SKIP: {
            // a CD repeats in units of 1/75 s; take one to three of those (or half of one) from the recent past
            static const float frames[4] = {1.f, 2.f, 3.f, 0.5f};
            fgLen = std::max (16, std::min (kFrag, (int)(frames[var] * sr / 75.f)));
            // Copy the most recent fgLen samples of the history, and mix in some sample-and-hold noise
            // that fades across the fragment, so a skip is audible even after silence.
            float peak = 0.f, hold = 0.f, ph = 1.f; const float rate = (600.f + 3000.f * rnd.uni ()) / sr;
            for (int i = 0; i < fgLen; i++) {
                ph += rate; if (ph >= 1.f) { ph -= 1.f; hold = rnd.bi (); }
                frag[i] = hist[(hw - fgLen + i) & (kHist - 1)] * 1.6f + hold * 0.3f * (1.f - (float)i / fgLen);   // own past + a little debris
                peak = std::max (peak, std::fabs (frag[i]));
            }
            // Bring the fragment to a usable level (at most four times louder).
            if (peak > 0.02f) { float g = 0.6f / peak; if (g > 4.f) g = 4.f; for (int i = 0; i < fgLen; i++) frag[i] *= g; }
            fgPos = 0; fgOff = 0;
            dur[v] = std::min (0.6f, stepSamples * (1 + (var & 1)) * (0.6f + 0.8f * decay) / sr); } break;
        case PLUG:
            dur[v] = std::min (0.7f, stepSamples * (2 + var) * (0.5f + decay) / sr);
            plPop = rnd.uni () < 0.5f ? 1.f : -1.f; plGate = 0.f; plNext = (int)(0.003f * sr); plPh = rnd.uni (); break;
        case DATA:
            dur[v] = 0.05f * d * (1.f + 0.4f * var); dtNext = 0; break;
        case ZIP:   // a train of clicks that speeds up or slows down
            dur[v] = 0.07f * d * (1.f + 0.3f * (var >> 1));
            if (var & 1) { zpA = 0.018f; zpB = 0.0012f; } else { zpA = 0.0012f; zpB = 0.018f; }
            zpAlt = var >= 2; zpNextT = 0.f; zpSign = 1.f; break;
        }
    }

    // Render one sample. add() applies velocity, level and pan, and also sums a mono copy for the
    // history buffer that Skip reads from.
    inline void tick (const float* level, float& l, float& r) {
        const float dt = 1.f / sr;
        const float n = noise.bi ();
        float lp, bp, hp, sumMono = 0.f;
        auto add = [&] (int v, float x) { x *= vel[v] * level[v]; l += x * panL[v]; r += x * panR[v]; sumMono += x; };
        // Tick: a constant level for a few samples, nothing else.
        if (on[TICK]) {
            add (TICK, tkSign * 1.2f);
            if (++tkN >= tkLen) on[TICK] = false;
        }
        // Crackle: at random moments a new pop of random size starts; each pop dies within a few samples.
        if (on[CRACKLE]) {
            if (rnd.uni () < crRate * dt) crImp = rnd.bi () * (0.4f + 0.6f * rnd.uni ()) * 1.7f;
            add (CRACKLE, crImp); crImp *= crK;
            if ((t[CRACKLE] += dt) > dur[CRACKLE]) on[CRACKLE] = false;
        }
        if (on[HISS]) {   // hard-edged block of static
            hsHp.tick (n, lp, bp, hp);
            add (HISS, hp * 0.85f);
            if ((t[HISS] += dt) > dur[HISS]) on[HISS] = false;
        }
        if (on[BITS]) {   // random bit stream at a low, drifting clock rate
            btPh += btRate * dt;
            if (btPh >= 1.f) { btPh -= 1.f; float x = noise.bi (); btHold = btBits == 1 ? (x < 0.f ? -1.f : 1.f) : std::floor (x * 2.f + 0.5f) * 0.5f; btRate *= btSweep; }
            add (BITS, btHold * 0.7f);
            if ((t[BITS] += dt) > dur[BITS]) on[BITS] = false;
        }
        if (on[DATA]) {   // noise whose band jumps every few milliseconds, with gaps
            if (--dtNext <= 0) {
                dtNext = (int)((0.001f + 0.006f * rnd.uni ()) * sr);
                dtBp.set (500.f * std::pow (2.f, rnd.uni () * 4.2f) * (0.7f + 0.6f * tone), 2.5f, sr);
                dtAmp = rnd.uni () < 0.2f ? 0.f : 0.4f + 0.6f * rnd.uni ();
            }
            dtBp.tick (n, lp, bp, hp);
            add (DATA, bp * dtAmp * 1.5f);
            if ((t[DATA] += dt) > dur[DATA]) on[DATA] = false;
        }
        // Zip: the gap between clicks moves geometrically from zpA to zpB across the event.
        if (on[ZIP]) {
            if (t[ZIP] >= zpNextT) {
                zpImp = zpSign * 1.2f; if (zpAlt) zpSign = -zpSign;
                float f = clamp01 (t[ZIP] / dur[ZIP]);
                zpNextT = t[ZIP] + zpA * std::pow (zpB / zpA, f);
            }
            add (ZIP, zpImp); zpImp *= 0.45f;
            if ((t[ZIP] += dt) > dur[ZIP]) on[ZIP] = false;
        }
        if (on[PLUG]) {   // contact pop, mains hum that makes and breaks while the plug slides in, then steady hum, then cut
            const float tt = t[PLUG];
            if (tt < dur[PLUG] * 0.4f) {
                if (--plNext <= 0) { plGate = plGate > 0.5f ? 0.f : 1.f; plPop += rnd.bi () * 0.6f; plNext = (int)((0.002f + 0.022f * rnd.uni ()) * sr); }
            } else if (plGate < 0.5f) { plGate = 1.f; plPop += 0.5f; }
            plPh += 50.f * dt; if (plPh >= 1.f) plPh -= 1.f;
            float s = std::sin (6.2831853f * plPh);
            float ph2 = plPh * 2.f; ph2 -= std::floor (ph2);
            float hum = std::tanh (s * (2.f + 6.f * tone)) * 0.45f + (ph2 < 0.07f ? 0.5f : -0.035f) * (0.4f + 0.6f * tone);
            add (PLUG, hum * plGate * 0.6f + plPop * 0.9f);
            plPop *= plPopK;
            if ((t[PLUG] += dt) > dur[PLUG]) on[PLUG] = false;
        }
        hist[hw] = sumMono; hw = (hw + 1) & (kHist - 1);   // what Skip can grab (never its own output)
        // Skip: play the fragment over and over. The jump at each wrap is the click of a skipping CD.
        if (on[SKIP]) {
            int i = fgPos + fgOff; if (i >= fgLen) i -= fgLen;
            add (SKIP, frag[i] * 1.3f);
            if (++fgPos >= fgLen) { fgPos = 0; if (rnd.uni () < 0.25f) fgOff = (int)(rnd.uni () * fgLen); }   // sometimes the laser lands elsewhere
            if ((t[SKIP] += dt) > dur[SKIP]) on[SKIP] = false;
        }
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
    float crPh = 1.f, crL = 0.f, crR = 0.f;   // master crusher

    void setSampleRate (double s) { sr = s; synth.setSampleRate ((float)s); gen.sampleRate = (float)s; }
    void reset () { qn = 0; lastStep = -1; stepsSinceEvolve = 0; expectedPpq = -1e9; freePpq = 0; wasPlaying = false; }
    // A MIDI note queues a trigger directly (with a random variant), so the pads can play the voices.
    void noteOn (int note, float velocity, int offset) {   // C1..G1 play the eight voices by hand
        int v = note - 36;
        if (v >= 0 && v < NV && qn < kQ) q[qn++] = {v, velocity, offset, (int)(synth.rnd.next () & 3)};
    }

    // Render n samples. hostPlaying / hostPpq / tempo / time signature come from the host.
    void process (float* outL, float* outR, int n, bool hostPlaying, double hostPpq, double tempo, int tsNum = 4, int tsDen = 4) {
        if (tempo < 20.0 || tempo > 400.0) tempo = 120.0;
        // How much musical time one sample covers, and how many samples one 16th note lasts.
        const double ppqPerSample = tempo / (60.0 * sr);
        const int stepSamples = (int)(0.25 / ppqPerSample);
        bool playing = hostPlaying || m.freeRun;
        double ppq = hostPlaying ? hostPpq : freePpq;
        int stepsPerBar = (tsDen > 0) ? (tsNum * 16) / tsDen : 16;
        if (stepsPerBar < 1 || stepsPerBar > 64) stepsPerBar = 16;
        // First call: build the first pattern.
        if (!gen.inited) gen.regenerate (m);
        // Transport just started: forget the last step so the first one is played.
        if (playing && !wasPlaying) { lastStep = -1; stepsSinceEvolve = 0; expectedPpq = -1e9; if (!hostPlaying) freePpq = ppq = 0.0; }
        wasPlaying = playing;
        synth.setCharacter (m.tone, m.decay, m.width, stepSamples);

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

        const float vol = m.volume * m.volume * 1.7f;
        // Crush: the output is only updated at a reduced rate (down to about 1/41 of the sample rate)
        // and rounded to fewer amplitude steps. Both get coarser together as the knob goes up.
        const float cr = clamp01 (m.crush);
        const float crRate = 1.f / (1.f + cr * cr * 40.f * (float)(sr / 44100.0));   // output sample clock, in cycles per sample
        const float crSteps = std::pow (2.f, 15.f - 12.5f * cr);                      // 16 bit down to about 3.5 bit
        for (int i = 0; i < n; i++) {
            // Start every queued trigger whose delay has run out; count down the others.
            // Removing swaps in the last entry, so k is only advanced when nothing was removed.
            for (int k = 0; k < qn;) {
                if (q[k].delay <= 0) { synth.trigger (q[k].voice, q[k].vel, q[k].pitch); q[k] = q[--qn]; }
                else { q[k].delay--; k++; }
            }
            float l = 0.f, r = 0.f;
            synth.tick (m.level, l, r);
            // Soft limiting of the mix before the crusher.
            l = std::tanh (l * 0.9f) * 1.1f; r = std::tanh (r * 0.9f) * 1.1f;
            if (cr > 0.001f) {
                crPh += crRate;
                if (crPh >= 1.f) { crPh -= 1.f; crL = std::floor (l * crSteps + 0.5f) / crSteps; crR = std::floor (r * crSteps + 0.5f) / crSteps; }
                l = crL; r = crR;
            }
            outL[i] = l * vol; outR[i] = r * vol;
        }
    }
};

} // namespace
