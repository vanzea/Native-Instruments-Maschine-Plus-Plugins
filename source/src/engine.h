// Slagwerk - evolving drum generator engine (header only, no dependencies)
// Pattern generator steered by macro parameters + eight synthesized drum voices.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#include "groove_core.h"

namespace slagwerk {

// The voices, in the order of the levels page and of MIDI notes 36 upward. NV = number of voices.
enum Voice { KICK = 0, CHAT, OHAT, CLAP, CLICK, SHAKER, NV };
static const int kSteps = 32;      // two bars of 16ths
static const int kStepsPerBar = 16;
static const int kNumStyles = 4;   // 0 Four, 1 Broken, 2 Half, 3 Minimal

// Everything the knobs control, as plain values (0..1 unless noted). The plug-in wrapper copies
// the host's parameter values in here before every block.
struct Macros {
    float density = 0.5f;     // how many hits
    float complexity = 0.4f;  // syncopation, ghost notes, extra voices
    float evolve = 0.35f;     // how fast the pattern rewrites itself (0 = frozen)
    float chaos = 0.15f;      // per-hit randomness that is not remembered
    float fill = 0.4f;        // fills at phrase ends
    float swing = 0.0f;       // delay of odd 16ths
    float balance = 0.5f;     // low drums <-> top percussion
    int   style = 0;
    float accent = 0.6f;      // dynamic contrast
    float tone = 0.5f;        // brightness / tuning
    float decay = 0.5f;       // global decay length
    float drive = 0.2f;       // saturation
    float volume = 0.7f;
    int   seed = 1;
    bool  freeRun = false;
    float level[NV] = {0.0f, 0.6f, 0.55f, 0.6f, 0.5f, 0.45f};   // kick off by default; no snare, no pitched perc
};

// Same xorshift32 generator as groove::Rng; this copy is used for audio noise, so drawing noise
// never disturbs the pattern's random sequence.
struct Rng {
    uint32_t s = 0x12345678u;
    void seed (uint32_t v) { s = v ? v : 0x9E3779B9u; for (int i = 0; i < 4; i++) next (); }
    inline uint32_t next () { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    inline float uni () { return (next () >> 8) * (1.0f / 16777216.0f); }      // 0..1
    inline float bi () { return uni () * 2.f - 1.f; }                          // -1..1
};

static inline float clamp01 (float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }
static inline float lerp (float a, float b, float t) { return a + (b - a) * t; }

// ---------------------------------------------------------------------------
// Pattern generator
// ---------------------------------------------------------------------------
// One note to play: which voice, how loud (0..1), how many samples from now, and which sound variant.
struct Trigger { int voice; float vel; int delay; int pitch; };

// The pattern generator. The rules live in groove::Core; this class adds what is specific to this
// kit: which voices play which role, the probability field (target), and the per-step playback.
class Generator : public groove::Core<Generator, NV, Macros> {
public:
    uint8_t pitch[NV][kSteps];    // pitch variant per cell (click)

    // ---- what the shared pattern logic (groove_core.h) needs to know about these voices
    // Hat, click and shaker are evenly spaced (Euclidean) voices; kick, open hat and clap are drawn
    // from the probability field.
    groove::Role role (int v) const { return (v == CHAT || v == CLICK || v == SHAKER) ? groove::EUCLID : groove::ANCHOR; }
    // How readily a voice leaves the bar for a polymetric cycle: click always may, shaker sometimes,
    // the hat never (it marks the pulse).
    float polyBias (int v) const { return v == CLICK ? 1.f : (v == SHAKER ? 0.35f : 0.f); }
    // The voices whose syncopation is steered toward the target (rule 4).
    bool mainVoice (int v) const { return v == KICK || v == CLAP; }
    void onHit (int v, int cell, const Macros&) { pitch[v][cell] = (uint8_t)(rng.next () & 3); }
    void copyCell (int v, int from, int to) { pitch[v][to] = pitch[v][from]; }

    // Probability that voice v plays on step s for the given macros.
    // THE PROBABILITY FIELD. This is where the styles are defined: for each voice and step, how
    // likely a hit is. A "return" inside a case is a fixed anchor (for example the four-on-the-floor
    // kick) that Balance and the tides do not touch; otherwise p is scaled by them at the end.
    // d = Density, c = Complex. Steps are numbered 0..15: 0, 4, 8, 12 are the beats.
    float target (int v, int s, const Macros& m) const {
        const int b = s & 15;              // step in bar
        const int bar = s >> 4;            // 0 or 1
        const float d = m.density, c = m.complexity;
        const bool odd = b & 1;
        const bool quarter = (b & 3) == 0;
        const bool off8 = (b & 3) == 2;    // offbeat eighth
        // Slow swell of this voice (see groove_core.h), stronger with Evolve.
        float tideMul = 1.f + 0.4f * m.evolve * std::sin (tide[v]);
        // Balance tilts the field between the low drums and the top percussion.
        float lowMul = lerp (1.25f, 0.55f, m.balance);
        float topMul = lerp (0.45f, 1.3f, m.balance);
        float p = 0.f;
        switch (v) {
        case KICK:
            switch (m.style) {
            case 0: // four on the floor
                if (quarter) return clamp01 (0.6f + d * 0.9f);
                p = c * d * ((b == 3 || b == 7 || b == 11 || b == 14 || b == 15) ? 0.45f : 0.12f);
                break;
            case 1: { // broken
                static const float w[16] = {1.f, 0, 0, .35f, 0, 0, .55f, .4f, 0, .15f, .8f, .3f, 0, .25f, .2f, .1f};
                if (b == 0) return 1.f;
                p = w[b] * (0.35f + 0.65f * d) * (b == 10 ? 1.f : (0.5f + c));
                if (bar == 1 && (b == 7 || b == 13)) p += 0.25f * c;
            } break;
            case 2: // half time
                if (b == 0) return 1.f;
                p = ((b == 10 || b == 11) ? 0.5f : (b == 3 || b == 6 || b == 14) ? 0.25f : 0.03f) * (0.3f + d) * (0.4f + c);
                break;
            default: // minimal
                if (b == 0) return clamp01 (0.5f + d);
                p = (quarter ? 0.35f * d : (odd ? 0.1f * c : 0.06f * c)) * (0.5f + d);
                break;
            }
            return clamp01 (p * lowMul * tideMul);
        // Clap: the backbeat (steps 4 and 12), on beat three in Half time, rare in Minimal.
        case CLAP:
            if (m.style == 2) p = (b == 8) ? 0.5f * d : 0.f;
            else if (m.style == 3) p = (b == 12 && bar == 1) ? 0.4f * d : 0.02f * c;
            else p = (b == 4 || b == 12) ? (0.15f + 0.6f * d) * (0.5f + 0.5f * c) : ((b == 11 || b == 15) ? 0.12f * c * d : 0.f);
            return clamp01 (p * tideMul);
        // Closed hat: off-beat 8ths in Four, straight 8ths in Broken and Half, sparse 16ths in Minimal.
        case CHAT:
            if (m.style == 0) p = off8 ? (0.45f + d) : (quarter ? d * 0.5f : d * c * 1.1f);
            else if (m.style == 3) p = odd ? d * c * 0.7f : d * 0.45f;
            else p = !odd ? (0.3f + d) : d * (0.25f + c);
            return clamp01 (p * topMul * tideMul);
        // Open hat: on off-beat 8ths, plus a little on step 14 as a pickup.
        case OHAT:
            p = off8 ? d * (m.style == 0 ? 0.3f : 0.14f) * (0.6f + c) : 0.f;
            if (b == 14) p += 0.12f * d;
            if (m.style == 3) p *= 0.4f;
            return clamp01 (p * topMul * tideMul);
        // Click: mostly on the odd 16ths, and the leading voice of the Minimal style.
        case CLICK:
            p = (odd ? 0.55f : 0.2f) * c * (0.25f + d);
            if (m.style == 3) p = (odd ? 0.6f : 0.35f) * (0.2f + 0.8f * c) * (0.3f + d);
            return clamp01 (p * topMul * tideMul);
        // Shaker: a steady 16th layer that only appears once Density (or Complex) is high enough.
        case SHAKER:
            p = (0.15f + 0.85f * d) * (odd ? 0.55f + 0.4f * c : 0.75f) * (m.style == 3 ? 0.5f : 0.9f);
            p *= clamp01 ((d - 0.25f) * 2.f + c * 0.5f);   // shaker only joins in busier grooves
            return clamp01 (p * topMul * tideMul);
        }
        return 0.f;
    }

    // Produce the triggers of one 16th step. stepInBar 0..15. Returns count.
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
        // ---- fills: last bar of a 4-bar phrase, longer every 8 bars
        // Fills: the last bar of every 4-bar phrase ends in a fill whose length follows the Fill knob;
        // every second phrase (bars 8, 16, ...) gets a longer one. fillPos rises from 0 to 1 across the fill.
        const int phraseBar = barCount & 3;
        const bool bigPhrase = (barCount & 7) == 7;
        int fillLen = (phraseBar == 3) ? (int)std::lround (m.fill * (bigPhrase ? 14.f : 8.f)) : 0;
        const bool inFill = fillLen > 0 && stepInBar >= 16 - fillLen;
        const float fillPos = inFill ? (stepInBar - (16 - fillLen) + 1) / (float)fillLen : 0.f;   // 0..1 rising
        const bool newPhrase = phraseBar == 0 && stepInBar == 0 && barCount > 0 && m.fill > 0.15f;

        const float acc = m.accent;
        for (int v = 0; v < NV; v++) {
            // st = strength of this voice on this step (0 = silent), s = the cell it came from.
            // t = how likely the style considers a hit here; above 0.9 it is an anchor that Chaos may not drop.
            int s; float st = cellAt (v, stepInBar, s);
            float t = role (v) == groove::ANCHOR ? target (v, s, m) : 0.4f;
            bool anchor = t > 0.9f;
            if (st > 0.f) {
                if (!anchor && rng.uni () < m.chaos * 0.35f && mayDeviate (m)) st = 0.f;   // dropped
            } else if (v != KICK && v != CLAP && rng.uni () < m.chaos * 0.14f * std::max (t, 0.12f) * 4.f && mayDeviate (m)) {
                st = 0.2f + 0.25f * rng.uni ();                                        // spontaneous ghost
            }
            // Chaos has now either dropped a written hit or added a soft ghost note (both within the
            // per-bar budget of rule 10). Nothing to play: next voice.
            if (st <= 0.f) continue;
            if (inFill) {
                if (v == KICK && bigPhrase && m.fill > 0.5f && stepInBar != 16 - fillLen) continue;  // kick drops out
                if ((v == CHAT || v == SHAKER || v == OHAT) && rng.uni () < 0.6f * m.fill) continue;
            }
            // dynamics: accent macro stretches or flattens velocities around 0.7
            // Accent stretches (or flattens) the written velocities around 0.7; Chaos adds random variation.
            float vel = 0.7f + (st - 0.7f) * (0.35f + 1.3f * acc);
            vel += m.chaos * 0.25f * rng.bi ();
            vel *= 1.f + (accentAt (v) - 1.f) * (0.4f + 0.8f * acc);          // accent cycle
            int delay = swingDelay;
            // Chaos also loosens the timing by up to 6 ms (never the kick).
            if (v != KICK && m.chaos > 0.05f) delay += (int)(rng.uni () * m.chaos * 0.006f * sampleRate);
            push (v, vel, delay, pitch[v][s]);
            if (int rc = ratchet (v, m))                                       // split into a burst of faster notes
                for (int k = 1; k <= rc; k++) push (v, vel * (1.f - 0.18f * k), delay + k * stepSamples / (rc + 1), pitch[v][s]);
        }
        // Tidy up: an open and a closed hat on the same step would fight.
        if (n > 1) { // open hat replaces closed hat on the same step
            bool oh = false; for (int i = 0; i < n; i++) if (out[i].voice == OHAT) oh = true;
            if (oh) for (int i = 0; i < n; i++) if (out[i].voice == CHAT) { out[i] = out[--n]; i--; }
        }
        // The fill itself: extra hits on top of the pattern, getting louder toward the bar line.
        if (inFill) {
            float pr = 0.45f + 0.5f * m.fill;
            if (rng.uni () < pr) {
                int v = fillPos > 0.5f ? CLAP : CLICK;   // fills: clicks building into a clap roll
                float vel = 0.35f + 0.6f * fillPos;
                push (v, vel, swingDelay, (int)(fillPos * 3.99f));
                if (m.fill > 0.6f && fillPos > 0.7f) push (v, vel * 0.8f, stepSamples / 2, 3);          // 32nd double
            }
            if (m.complexity > 0.5f && rng.uni () < 0.3f * m.fill) push (CLICK, 0.5f + 0.4f * fillPos, stepSamples / 2, 2);
        }
        // An open hat marks the start of a new phrase, like a crash cymbal.
        if (newPhrase) push (OHAT, 0.85f + 0.15f * m.fill, 0, 0);
        return n;
    }
};

// ---------------------------------------------------------------------------
// Drum synthesis
// ---------------------------------------------------------------------------
// State variable filter in the "topology preserving" form (Zavalishin / Cytomic). One tick gives
// low-pass, band-pass and high-pass outputs at once and stays stable when the cutoff is changed
// while running. fc = cutoff in Hz, q = resonance (0.707 = flat).
struct SVF { // TPT state variable filter
    float ic1 = 0, ic2 = 0, g = 0, k = 1, a1 = 0, a2 = 0, a3 = 0;
    void set (float fc, float q, float sr) {
        fc = std::min (fc, sr * 0.45f);
        g = std::tan (3.14159265f * fc / sr); k = 1.f / q;
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline void tick (float x, float& lp, float& bp, float& hp) {
        float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2;
        lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    void reset () { ic1 = ic2 = 0; }
};

// The drum sounds. Each voice is a small recipe of oscillators, noise, filters and envelopes in
// the tradition of the analogue drum machines. trigger() starts a voice, tick() renders one sample.
class Synth {
public:
    float sr = 44100.f;
    Rng noise;
    // shared per-voice state
    // amp = current envelope level, ampK = per-sample decay factor, vel = velocity of the last hit.
    float amp[NV] = {0}, ampK[NV] = {0}, vel[NV] = {0};
    float t[NV] = {0};            // seconds since trigger
    bool on[NV] = {false};
    // kick
    float kPhase = 0, kF0 = 50, kFs = 200, kPitchK = 0, kPe = 0;
    // hats (shared metal oscillator bank)
    float hPh[6] = {0}; float hFreq[6]; SVF chHp, ohHp;
    // clap
    SVF cBp; float cTail = 0, cTailK = 0;
    // click
    float ckPhase = 0, ckF = 3000;
    // shaker
    SVF shBp; float shAtk = 0;
    float tone = 0.5f, decay = 0.5f;

    void setSampleRate (float s) { sr = s; setCharacter (tone, decay, true); }

    // Recompute everything that depends on the Tone and Decay knobs (only when they moved).
    void setCharacter (float tn, float dc, bool force = false) {
        if (!force && std::fabs (tn - tone) < 0.004f && std::fabs (dc - decay) < 0.004f) return;
        tone = tn; decay = dc;
        // Six square waves at fixed, unrelated frequencies: the metallic hi-hat source of the
        // Roland TR-808. Tone scales them all.
        static const float base[6] = {205.3f, 304.4f, 369.6f, 522.7f, 540.f, 800.f};
        float mul = 1.6f + 1.6f * tone;
        for (int i = 0; i < 6; i++) hFreq[i] = base[i] * mul;
        chHp.set (5500.f + 5000.f * tone, 1.2f, sr);
        ohHp.set (4500.f + 4500.f * tone, 1.0f, sr);
        cBp.set (900.f + 900.f * tone, 2.2f, sr);
        shBp.set (4500.f + 4500.f * tone, 1.6f, sr);
    }

    // Per-sample multiplier for an exponential decay with the given time constant.
    inline float decK (float seconds) const { return std::exp (-1.f / (std::max (0.0005f, seconds) * sr)); }

    // Start a voice. d scales all decay times with the Decay knob.
    void trigger (int v, float velocity, int pitchVar) {
        float d = 0.35f + 1.3f * decay;   // decay scale 0.35..1.65
        vel[v] = velocity; t[v] = 0; on[v] = true; amp[v] = 1.f;
        switch (v) {
        case KICK:
            // Kick: a sine that starts high (kFs) and drops quickly to its base pitch (kF0).
            kPhase = 0; kPe = 1.f; kF0 = 42.f + 16.f * tone; kFs = kF0 * (3.5f + 3.f * velocity);
            kPitchK = decK (0.018f + 0.02f * decay); ampK[v] = decK (0.09f * d + 0.03f); break;
        case CHAT:
            // A closed hat cuts off a ringing open hat, as on a real hi-hat.
            ampK[v] = decK (0.022f * d * (0.6f + 0.6f * velocity)); on[OHAT] = false; break;   // choke open hat
        case OHAT:
            ampK[v] = decK (0.22f * d + 0.05f); break;
        case CLAP:
            // Clap: the bursts are shaped in tick(); here only the tail is prepared.
            ampK[v] = decK (0.008f); cTail = 0.f; cTailK = decK (0.09f * d); break;
        case CLICK: {
            static const float f[4] = {2200.f, 3100.f, 4400.f, 6200.f};
            ckF = f[pitchVar & 3] * (0.8f + 0.5f * tone); ckPhase = 0; ampK[v] = decK (0.0022f + 0.004f * decay); } break;
        case SHAKER:
            shAtk = 0.f; ampK[v] = decK (0.03f * d * (0.6f + 0.6f * velocity)); break;
        }
    }

    // Renders one sample of all voices into l/r (adds).
    inline void tick (const float* level, float& l, float& r) {
        const float dt = 1.f / sr;
        const float twoPi = 6.2831853f;
        // One white-noise sample shared by all voices this tick.
        float n = noise.bi ();
        // metal bank only when a hat sounds
        float metal = 0.f;
        if (on[CHAT] || on[OHAT]) {
            for (int i = 0; i < 6; i++) {
                hPh[i] += hFreq[i] * dt; if (hPh[i] >= 1.f) hPh[i] -= 1.f;
                metal += hPh[i] < 0.5f ? 1.f : -1.f;
            }
            metal = metal * (1.f / 6.f) * 0.7f + n * 0.3f;
        }
        float lp, bp, hp;
        // Kick: pitch-swept sine, a 2 ms noise click at the start, soft saturation.
        if (on[KICK]) {
            float f = kF0 + (kFs - kF0) * kPe; kPe *= kPitchK;
            kPhase += f * dt; if (kPhase >= 1.f) kPhase -= 1.f;
            float x = std::sin (twoPi * kPhase) * amp[KICK];
            if (t[KICK] < 0.002f) x += n * 0.25f * (1.f - t[KICK] / 0.002f);
            x = std::tanh (x * 1.6f) * 0.9f * vel[KICK] * level[KICK];
            l += x; r += x;
            amp[KICK] *= ampK[KICK]; t[KICK] += dt; if (amp[KICK] < 0.0008f) on[KICK] = false;
        }
        // Closed hat: the metal bank through a high-pass, short decay. Slightly right of centre.
        if (on[CHAT]) {
            chHp.tick (metal, lp, bp, hp);
            float x = hp * amp[CHAT] * vel[CHAT] * level[CHAT] * 1.5f;
            l += x * 0.75f; r += x * 1.05f;
            amp[CHAT] *= ampK[CHAT]; if (amp[CHAT] < 0.0008f) on[CHAT] = false;
        }
        // Open hat: same source, lower high-pass, long decay. Slightly left of centre.
        if (on[OHAT]) {
            ohHp.tick (metal, lp, bp, hp);
            float x = hp * amp[OHAT] * vel[OHAT] * level[OHAT] * 1.2f;
            l += x * 1.05f; r += x * 0.75f;
            amp[OHAT] *= ampK[OHAT]; if (amp[OHAT] < 0.0008f) on[OHAT] = false;
        }
        // Clap: band-passed noise shaped as several hands clapping not quite together.
        if (on[CLAP]) {
            // three short bursts 10 ms apart, then a tail
            float tt = t[CLAP];
            float burst = 0.f;
            if (tt < 0.04f) for (int i = 0; i < 3; i++) { float ti = tt - 0.011f * i; if (ti >= 0.f) burst += std::exp (-ti * 220.f); }
            if (tt > 0.028f && cTail == 0.f) cTail = 1.f;
            cBp.tick (n, lp, bp, hp);
            float env = std::min (1.f, burst) * (tt < 0.035f ? 1.f : 0.f) + cTail * 0.55f;
            float x = bp * env * vel[CLAP] * level[CLAP] * 1.6f;
            l += x * 1.0f; r += x * 0.9f;
            cTail *= cTailK; t[CLAP] += dt;
            if (tt > 0.04f && cTail < 0.0008f) on[CLAP] = false;
        }
        // Click: a very short sine blip with a one-sample spike at the start.
        if (on[CLICK]) {
            ckPhase += ckF * dt; if (ckPhase >= 1.f) ckPhase -= 1.f;
            float x = (std::sin (twoPi * ckPhase) + (t[CLICK] < dt * 1.5f ? 1.f : 0.f)) * amp[CLICK] * vel[CLICK] * level[CLICK] * 0.8f;
            l += x * 1.1f; r += x * 0.7f;
            amp[CLICK] *= ampK[CLICK]; t[CLICK] += dt; if (amp[CLICK] < 0.0008f) on[CLICK] = false;
        }
        // Shaker: band-passed noise with a soft 4 ms attack.
        if (on[SHAKER]) {
            shBp.tick (n, lp, bp, hp);
            shAtk = std::min (1.f, shAtk + dt / 0.004f);
            float x = bp * shAtk * amp[SHAKER] * vel[SHAKER] * level[SHAKER] * 1.3f;
            l += x * 0.7f; r += x * 1.1f;
            amp[SHAKER] *= ampK[SHAKER]; if (amp[SHAKER] < 0.0008f) on[SHAKER] = false;
        }
    }
};

// ---------------------------------------------------------------------------
// Engine: clock following + generator + synth
// ---------------------------------------------------------------------------
// Ties everything together: follows the host's clock, asks the Generator for triggers on every
// 16th note, and renders the Synth sample by sample.
class Engine {
public:
    Macros m;
    Generator gen;
    Synth synth;
    double sr = 44100.0;
    // clock state
    // ppq = musical position in quarter notes, as hosts report it. freePpq is our own position when
    // Clock = Free; expectedPpq is where the next block should start if the host plays on linearly.
    double freePpq = 0.0;
    double expectedPpq = -1e9;
    long long lastStep = -1;
    int stepsSinceEvolve = 0;
    bool wasPlaying = false;
    // delayed triggers
    static const int kQ = 96;
    Trigger q[kQ]; int qn = 0;

    void setSampleRate (double s) { sr = s; synth.setSampleRate ((float)s); gen.sampleRate = (float)s; }
    void reset () { qn = 0; lastStep = -1; stepsSinceEvolve = 0; expectedPpq = -1e9; freePpq = 0; wasPlaying = false; }

    // A MIDI note queues a trigger directly, so the pads can play the voices.
    void noteOn (int note, float velocity, int offset) {   // manual triggering: C1..G1
        int v = note - 36;
        if (v >= 0 && v < NV && qn < kQ) q[qn++] = {v, velocity, offset, 1};
    }

    // hostPlaying/hostPpq/tempo come from the host's process context.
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
        synth.setCharacter (m.tone, m.decay);

        if (playing && ppq >= -1e-9) {
            // The position is not where the previous block ended: the host looped or jumped. Forget the
            // last step so that the step at the new position is played even if it has the same number.
            if (std::fabs (ppq - expectedPpq) > 0.01) lastStep = -1;      // transport jumped or looped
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
                    // evolve on every downbeat, however the host loops; never twice within half a bar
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

        // render
        // Drive: gain into a tanh saturator; norm keeps the peak level the same at any Drive setting.
        // Volume is squared for a more natural knob feel.
        const float drive = 1.f + 5.f * m.drive * m.drive;
        const float norm = 1.f / std::tanh (drive * 0.9f);
        const float vol = m.volume * m.volume * 1.4f;
        for (int i = 0; i < n; i++) {
            // Start every queued trigger whose delay has run out; count down the others.
            // Removing swaps in the last entry, so k is only advanced when nothing was removed.
            for (int k = 0; k < qn;) {
                if (q[k].delay <= 0) { synth.trigger (q[k].voice, q[k].vel, q[k].pitch); q[k] = q[--qn]; }
                else { q[k].delay--; k++; }
            }
            float l = 0.f, r = 0.f;
            synth.tick (m.level, l, r);
            l = std::tanh (l * drive * 0.9f) * norm * vol;
            r = std::tanh (r * drive * 0.9f) * norm * vol;
            outL[i] = l; outR[i] = r;
        }
    }
};

} // namespace
