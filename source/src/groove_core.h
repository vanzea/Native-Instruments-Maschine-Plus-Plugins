// Shared pattern logic for Slagwerk, Lood and Storing (header only).
//
// Version 2 of the generator. The macros still define a probability field per voice and step
// (the engine's target() function), but patterns are no longer redrawn cell by cell at random.
// The rules, and where they come from:
//
//  1. REPEAT, THEN VARY. One bar (A) is the motif; a second bar (B) is A with a few changes in
//     its second half. A 4-bar phrase plays A A' A B, where A' is A with B's last beat as an
//     "answer". Nothing changes inside a phrase, so the loop can be learned by the listener.
//  2. CHANGE AT THE SEAMS. Evolution happens on phrase boundaries (every 4 bars, more every 16),
//     not on every bar, and each change is one small, audible operation, not a re-roll.
//  3. EVEN SPACING. Top voices are Euclidean rhythms: k hits spread as evenly as possible over
//     the cycle (Toussaint). Density sets k directly; evolution rotates the pattern or changes
//     k by one, so every intermediate state is still a coherent rhythm.
//  4. MEDIUM SYNCOPATION. Changes to the main voices are accepted only if they move the bar's
//     syncopation toward a target set by Complex. Groove research finds an inverted U: medium
//     syncopation works best, too little is dull and too much loses the beat (Witek et al.).
//  5. POLYMETER. At higher Complex some top voices loop over 3, 5, 6, 7, 10 or 12 steps against
//     the 16-step bar and never reset, so the combined pattern only repeats after many bars.
//  6. INTERLOCK. A top voice is rotated to where the style wants it and away from steps the
//     other top voices already use, so the voices fill each other's gaps.
//  7. ACCENT CYCLES. A voice can carry a loud-soft cycle of 3, 4 or 6 steps over its hits,
//     which gives a cross-rhythm in the dynamics without adding notes.
//  8. DISPLACEMENT. A voice can be shifted a 16th early or late for a phrase and then put back.
//  9. RATCHETS. A hit can occasionally split into a burst of faster notes (Chaos x Complex).
// 10. LIMITED SURPRISE. Chaos deviations are capped per bar, so most bars play exactly as written.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>


// HOW TO READ THIS FILE
// Core is a class template used through the "curiously recurring template pattern" (CRTP): each
// plug-in's Generator derives from Core<Generator, NV, Macros>. Core holds the pattern and the rules;
// the Generator supplies what is specific to its kit (see "D provides" below). Core calls those
// functions through self(), which the compiler resolves at build time, so there are no virtual calls.

// Time units used everywhere:
//   step  = one 16th note; a bar has 16 steps (the engines assume 4/4 for the pattern itself)
//   cell  = an index 0..31 into a voice's row: 0..15 is bar A, 16..31 is bar B
//   phrase = 4 bars
// A cell holds a strength: 0 = silent, otherwise roughly the velocity (0.1..1) of the hit.

namespace groove {

// Small, fast pseudo-random generator (xorshift32). Deterministic: the same Seed knob value always
// gives the same sequence, which is what makes a Seed reproducible.
struct Rng {
    uint32_t s = 0x12345678u;
    // A zero state would stay zero forever, so it is replaced by a constant. The four warm-up
    // rounds spread out seeds that differ in only a few bits.
    void seed (uint32_t v) { s = v ? v : 0x9E3779B9u; for (int i = 0; i < 4; i++) next (); }
    // The three shifts of the classic xorshift32 step.
    inline uint32_t next () { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    // Uniform float in [0, 1): the top 24 bits (a float's mantissa size) divided by 2^24.
    inline float uni () { return (next () >> 8) * (1.0f / 16777216.0f); }
    // Uniform float in [-1, 1).
    inline float bi () { return uni () * 2.f - 1.f; }
    // Uniform integer 0..n-1 (0 when n is not positive).
    inline int range (int n) { return n > 0 ? (int)(next () % (uint32_t)n) : 0; }
};

// The two ways a voice gets its pattern:
//   ANCHOR: drawn cell by cell from the probability field (kick, clap, bass, big events)
//   EUCLID: an evenly spaced rhythm described by (hits, rotation, cycle length) (hats, ticks, perc)
enum Role { ANCHOR = 0, EUCLID = 1 };

// Metrical weight of a step in a 4/4 bar of 16ths: how strongly the listener expects a beat there.
// Downbeat 1.0, beat three 0.85, beats two and four 0.7, off-beat 8ths 0.45, the other 16ths 0.25.
// Used for default velocities and for the syncopation measure.
static inline float metric (int s) {
    s &= 15;
    if (s == 0) return 1.0f;
    if (s == 8) return 0.85f;
    if ((s & 3) == 0) return 0.7f;
    if ((s & 1) == 0) return 0.45f;
    return 0.25f;
}

// Euclidean rhythm E(k, n), rotated: is step i a hit?
// k hits spread as evenly as possible over n steps. Step j is a hit when (j*k) mod n < k: the
// running sum j*k crosses a multiple of n exactly k times in n steps, at near-equal distances.
// rot shifts the whole pattern to the right by rot steps.
static inline bool euclidHit (int i, int k, int n, int rot) {
    if (k <= 0 || n <= 0) return false;
    if (k >= n) return true;
    // Undo the rotation; the double modulo keeps the result positive for negative i - rot.
    int j = (((i - rot) % n) + n) % n;
    return ((j * k) % n) < k;
}

// Syncopation of one 16-step row: a hit on a weak step whose next stronger step is silent.
// This follows the usual definition (Longuet-Higgins and Lee): the ear hears a syncopation when a
// note sounds on a weak step and the stronger step after it stays empty. The amount added is the
// difference in metrical weight, so an anticipated downbeat counts more than an anticipated 8th.
// row points at 16 cells of one bar.
static inline float syncopation (const float* row) {
    float sy = 0.f;
    for (int s = 1; s < 16; s++) {
        if (row[s] <= 0.f) continue;
        // s & -s isolates the lowest set bit of s. Adding it gives the next step that lies on a coarser
        // grid: 1 -> 2, 2 -> 4, 6 -> 8, 12 -> 16 (which wraps to the next downbeat).
        int n = s + (s & -s);                 // next metrically stronger step
        if (row[n & 15] <= 0.f) sy += metric (n) - metric (s);
    }
    return sy;
}

// D provides:  float target (int voice, int step0to31, const M&) const;
//              Role  role (int voice) const;
//              float polyBias (int voice) const;      // 0..1, how willing the voice is to go polymetric
//              bool  mainVoice (int voice) const;     // counted in the syncopation measure
//              void  onHit (int voice, int cell, const M&);   // fill per-cell extras (pitch, length)
//              void  copyCell (int voice, int from, int to);  // copy those extras

// Template parameters: D = the deriving Generator, N = number of voices, M = the Macros struct
// (must have density, complexity, evolve, chaos, balance, style and seed).
template <class D, int N, class M>
class Core {
public:
    // ---- the pattern itself
    float pat[N][32];             // cells 0..15 = bar A (the motif), 16..31 = bar B (its variation)
    // ---- per-voice description of a EUCLID voice (unused values stay at their defaults for ANCHOR voices)
    uint8_t cyc[N];               // loop length in steps; 16 = follows the bar
    uint8_t accPer[N], accPh[N];  // accent cycle (0 = none)
    // rot = rotation of the Euclidean pattern, hits = its number of hits per cycle,
    // shift = displacement in steps (-1, 0 or +1) applied at playback (rule 8)
    int8_t rot[N], hits[N], shift[N];
    // ---- state
    Rng rng;
    int barCount = 0;             // bars since start; never loops
    long long gstep = 0;          // steps since start; never loops
    // A slow sine per voice (phase and speed). The engines multiply a voice's probabilities by it, so
    // voices swell and recede over many bars, each at its own rate.
    float tide[N], tideRate[N];
    // The macro values the current pattern was built for; followMacros() compares against these.
    M last;
    bool inited = false;
    float sampleRate = 44100.f;
    int devThisBar = 0;           // chaos deviations used in the current bar
    int opsDone = 0;              // evolution operations so far (for tests)

    // CRTP access to the deriving Generator.
    D& self () { return static_cast<D&> (*this); }
    const D& self () const { return static_cast<const D&> (*this); }

    // ---------------------------------------------------------------- building
    // Switch one cell on or off. A hit gets its strength (velocity) here:
    //   flat          fixed 0.72, used for polymetric voices, where the bar's metre should not show
    //   ghost         a soft note, for anchor voices on steps the probability field rates as unlikely
    //   otherwise     louder on metrically strong steps, plus a little random variation
    // onHit() lets the Generator store its own per-cell data (pitch, length, sound variant).
    void setCell (int v, int cell, bool hit, const M& m, bool flat = false) {
        if (!hit) { pat[v][cell] = 0.f; return; }
        float t = self ().target (v, cell, m);
        float w = metric (cell);
        float vel;
        if (flat) vel = 0.72f;
        else if (self ().role (v) == ANCHOR && t < 0.3f) vel = 0.25f + 0.28f * rng.uni ();   // ghost
        else vel = 0.55f + 0.4f * w + 0.06f * rng.bi ();
        pat[v][cell] = std::min (1.f, std::max (0.1f, vel));
        self ().onHit (v, cell, m);
    }

    // Rule 3: the sum of a voice's 16 probabilities is the number of hits it would have on average
    // if drawn at random. That number becomes k of the Euclidean rhythm, so Density sets it directly.
    int euclidCount (int v, const M& m) const {      // expected number of hits per bar from the probability field
        float sum = 0.f;
        for (int s = 0; s < 16; s++) sum += self ().target (v, s, m);
        int k = std::max (0, std::min (16, (int)std::lround (sum)));
        if (m.complexity < 0.3f) {                    // low Complex: only metrically regular counts (1, 2, 4, 8, 16)
            static const int reg[6] = {0, 1, 2, 4, 8, 16};
            int best = 0; for (int i = 1; i < 6; i++) if (std::abs (reg[i] - k) < std::abs (reg[best] - k)) best = i;
            k = reg[best];
        }
        return k;
    }

    // Rule 6 helper. Polymetric voices are left out: they move against the bar anyway.
    int collisions (int v, int step) const {         // other top voices already on this step
        int c = 0;
        for (int o = 0; o < N; o++)
            if (o != v && self ().role (o) == EUCLID && cyc[o] == 16 && pat[o][step & 15] > 0.f) c++;
        return c;
    }

    // Rule 6: try every rotation of E(k, len) and keep the one that scores best. A rotation scores
    // higher when its hits land on steps the style's probability field likes, and lower when they
    // land on steps other top voices already use. The tiny random term breaks ties.
    int bestRotation (int v, int k, int len, const M& m) {
        float best = -1e9f; int bestR = 0;
        for (int r = 0; r < len; r++) {
            float score = 0.01f * rng.uni ();
            for (int i = 0; i < len; i++)
                if (euclidHit (i, k, len, r)) {
                    score += self ().target (v, i & 15, m);
                    if (len == 16) score -= 0.35f * collisions (v, i);
                }
            if (score > best) { best = score; bestR = r; }
        }
        return bestR;
    }

    // For a polymetric voice only cells 0..len-1 are meaningful (cellAt reads them with a wrap).
    // Bar B starts as a copy of bar A.
    void fillEuclid (int v, const M& m) {             // write the voice's row from (hits, rot, cyc)
        const int len = cyc[v];
        const bool flat = len != 16;
        for (int i = 0; i < 16; i++) {
            bool h = i < len && euclidHit (i, hits[v], len, rot[v]);
            setCell (v, i, h, m, flat);
            pat[v][i + 16] = pat[v][i];
            self ().copyCell (v, i, i + 16);
        }
    }

    // Build a EUCLID voice from scratch: choose the cycle length (rule 5), the hit count (rule 3),
    // the rotation (rule 6) and possibly an accent cycle (rule 7).
    void buildEuclid (int v, const M& m, bool allowPoly) {
        int k16 = euclidCount (v, m);
        cyc[v] = 16;
        if (allowPoly && k16 > 0 && rng.uni () < m.complexity * 0.45f * self ().polyBias (v)) {
            // Cycle lengths that do not divide 16, so they drift against the bar. 12 and 5 appear twice,
            // which makes them the most likely.
            static const uint8_t lens[8] = {12, 6, 10, 5, 7, 3, 12, 5};
            cyc[v] = lens[rng.range (8)];
        }
        // Scale the hit count to the shorter cycle, keeping at least one hit and at least one gap.
        int k = cyc[v] == 16 ? k16 : std::max (k16 > 0 ? 1 : 0, std::min ((int)cyc[v] - 1, (int)std::lround (k16 * cyc[v] / 16.f)));
        hits[v] = (int8_t)k;
        rot[v] = (int8_t)bestRotation (v, k, cyc[v], m);
        accPer[v] = 0; accPh[v] = 0;
        // Accent cycles only make sense on a busy voice. Period 6 is the rarest and needs Complex;
        // otherwise 3 (a dotted-8th feel) or 4 (on the beat).
        if (k >= 5 * cyc[v] / 16 + 1) {
            float r = rng.uni ();
            if (r < 0.2f + 0.45f * m.complexity) accPer[v] = r < 0.25f * m.complexity ? 6 : (rng.uni () < 0.6f ? 3 : 4);
            accPh[v] = (uint8_t)rng.range (std::max (1, (int)accPer[v]));
        }
        fillEuclid (v, m);
    }

    // Build an ANCHOR voice from scratch: every cell is a coin flip weighted by the probability field.
    void buildAnchor (int v, const M& m) {
        for (int s = 0; s < 16; s++) setCell (v, s, rng.uni () < self ().target (v, s, m), m);
        copyAtoB (v, m);
    }
    void copyAtoB (int v, const M& m) {
        for (int s = 0; s < 16; s++) { pat[v][s + 16] = pat[v][s]; self ().copyCell (v, s, s + 16); }
        (void)m;
    }

    // Total syncopation of the main voices in bar 0 (A) or 1 (B).
    float mainSync (int bar) const {
        float sy = 0.f;
        for (int v = 0; v < N; v++) if (self ().mainVoice (v)) sy += syncopation (&pat[v][bar * 16]);
        return sy;
    }
    // Rule 4: the amount of syncopation aimed for. Complex 0 gives almost none, Complex 100 about 2.75.
    float syncTarget (const M& m) const { return 0.15f + 2.6f * m.complexity; }

    // Flip one uncertain cell of an anchor voice, keeping it only if syncopation moves toward its target.
    // Returns true when a cell was changed. fromStep restricts the change to the end of the bar.
    bool mutateAnchor (int v, int bar, const M& m, int fromStep = 0) {
        for (int tries = 0; tries < 12; tries++) {
            int s = fromStep + rng.range (16 - fromStep);
            int cell = bar * 16 + s;
            float t = self ().target (v, cell, m);
            if (t < 0.03f || t > 0.7f) continue;                  // never touch anchors, likely backbeats or forbidden steps
            const bool was = pat[v][cell] > 0.f;
            if (!was && rng.uni () > t * 2.5f + 0.1f) continue;   // additions still follow the probability field
            const float before = std::fabs (mainSync (bar) - syncTarget (m));
            const float old = pat[v][cell];
            setCell (v, cell, !was, m);
            const float after = std::fabs (mainSync (bar) - syncTarget (m));
            // A change that moves away from the target is undone, except for 15 % of the cases: a little
            // freedom keeps the search from getting stuck. Non-main voices are not steered at all.
            if (self ().mainVoice (v) && after > before + 0.01f && rng.uni () > 0.15f) { pat[v][cell] = old; continue; }
            return true;
        }
        return false;
    }

    // Bar B = bar A with a few changes in its second half (the turnaround).
    void makeB (const M& m) {
        for (int v = 0; v < N; v++) if (self ().role (v) == ANCHOR) copyAtoB (v, m);
        // One to four changes, depending on Complex.
        int n = 1 + (int)std::lround (m.complexity * 3.f);
        for (int i = 0; i < n; i++) {
            int v = rng.range (N);
            if (self ().role (v) == ANCHOR) mutateAnchor (v, 1, m, 8);
            else if (cyc[v] == 16) {                               // top voice: drop or add one hit near the end
                int s = 10 + rng.range (6);
                setCell (v, 16 + s, !(pat[v][16 + s] > 0.f), m);
            }
        }
    }

    // Start completely fresh from the Seed: new tides, empty rows, a new pattern, counters at zero.
    void regenerate (const M& m) {
        rng.seed ((uint32_t)m.seed * 2654435761u + 17u);
        for (int v = 0; v < N; v++) {
            // Random start phase; one full tide takes 6 to 26 bars when Evolve is at 70.
            tide[v] = rng.uni () * 6.2831853f; tideRate[v] = 6.2831853f / (6.f + rng.uni () * 20.f);
            cyc[v] = 16; accPer[v] = 0; accPh[v] = 0; rot[v] = 0; hits[v] = 0; shift[v] = 0;
            for (int s = 0; s < 32; s++) pat[v][s] = 0.f;
        }
        rebuild (m, true);
        last = m; barCount = 0; gstep = 0; devThisBar = 0; inited = true;
    }

    // Build all voices for the current macros. Order matters: anchors first, then their syncopation is
    // settled, then the top voices are fitted around what is there, then bar B is derived.
    void rebuild (const M& m, bool allowPoly) {
        for (int v = 0; v < N; v++) if (self ().role (v) == ANCHOR) buildAnchor (v, m);
        // settle the main voices toward the syncopation target before anything else is placed
        for (int i = 0; i < 24; i++) {
            if (std::fabs (mainSync (0) - syncTarget (m)) < 0.25f) break;
            int v = rng.range (N);
            if (self ().role (v) == ANCHOR && self ().mainVoice (v)) mutateAnchor (v, 0, m);
        }
        for (int v = 0; v < N; v++) if (self ().role (v) == EUCLID) { for (int s = 0; s < 32; s++) pat[v][s] = 0.f; }
        for (int v = 0; v < N; v++) if (self ().role (v) == EUCLID) buildEuclid (v, m, allowPoly);
        makeB (m);
    }

    // ---------------------------------------------------------------- following the knobs (called every beat)
    // A new Seed or Style rebuilds everything. A moved Density, Complex or Balance knob adapts the
    // existing pattern instead, so turning a knob never makes the groove jump to something unrelated.
    void followMacros (const M& m) {
        if (!inited || m.seed != last.seed) { regenerate (m); return; }
        if (m.style != last.style) { rebuild (m, true); last = m; return; }
        float delta = std::fabs (m.density - last.density) + std::fabs (m.complexity - last.complexity) + std::fabs (m.balance - last.balance);
        if (delta <= 0.01f) return;
        for (int v = 0; v < N; v++) {
            if (self ().role (v) == EUCLID) {                      // density sets the hit count directly
                int k16 = euclidCount (v, m);
                int k = cyc[v] == 16 ? k16 : std::max (k16 > 0 ? 1 : 0, std::min ((int)cyc[v] - 1, (int)std::lround (k16 * cyc[v] / 16.f)));
                if (k != hits[v]) { hits[v] = (int8_t)k; fillEuclid (v, m); }
            } else {
                // Anchor voices: revisit a number of random cells proportional to how far the knobs moved.
                // Near-certain steps are forced on, near-impossible ones off, the rest goes through mutateAnchor.
                int n = std::min (16, (int)(delta * 16.f * 2.5f) + 1);
                for (int i = 0; i < n; i++) {
                    int s = rng.range (16); float t = self ().target (v, s, m);
                    if (t > 0.9f) setCell (v, s, true, m); else if (t < 0.03f) setCell (v, s, false, m); else mutateAnchor (v, 0, m);
                }
            }
        }
        makeB (m);
        last = m;
    }

    // ---------------------------------------------------------------- evolution
    // One evolution operation (rule 2): pick a random voice and change one thing about it.
    void evolveOp (const M& m) {
        opsDone++;
        int v = rng.range (N);
        if (self ().role (v) == EUCLID) {
            float r = rng.uni ();
            if (r < 0.35f) {                                       // rotate by one step
                rot[v] = (int8_t)((rot[v] + (rng.next () & 1 ? 1 : cyc[v] - 1)) % cyc[v]); fillEuclid (v, m);
            } else if (r < 0.6f) {                                 // one hit more or fewer, toward what the field (and its tide) asks
                int k16 = euclidCount (v, m);
                int want = cyc[v] == 16 ? k16 : (int)std::lround (k16 * cyc[v] / 16.f);
                int k = hits[v] + (want > hits[v] ? 1 : (want < hits[v] ? -1 : (rng.next () & 1 ? 1 : -1)));
                hits[v] = (int8_t)std::max (0, std::min ((int)cyc[v], k)); fillEuclid (v, m);
            } else if (r < 0.75f) {                                // change the accent cycle
                static const uint8_t per[5] = {0, 3, 4, 6, 3};
                accPer[v] = per[rng.range (5)]; accPh[v] = (uint8_t)rng.range (std::max (1, (int)accPer[v]));
            } else if (r < 0.75f + 0.15f * m.complexity) {         // enter or leave polymeter
                buildEuclid (v, m, cyc[v] == 16);
            } else {                                               // displace by a 16th, or put back
                shift[v] = shift[v] ? 0 : (int8_t)(rng.next () & 1 ? 1 : -1);
            }
        } else {
            // Anchor voice: usually flip one cell (steered by rule 4); otherwise displace it (rule 8),
            // but never the main voices, which keep the beat where it is.
            if (rng.uni () < 0.7f) { if (mutateAnchor (v, 0, m)) copyAtoB (v, m); }
            else if (!self ().mainVoice (v)) shift[v] = shift[v] ? 0 : (int8_t)(rng.next () & 1 ? 1 : -1);
        }
    }

    // Called by the engine on every downbeat. Counts bars, resets the chaos budget, moves the tides and
    // decides how many operations happen now.
    void evolveBar (const M& m) {
        barCount++;
        devThisBar = 0;
        if (m.evolve <= 0.001f) return;
        for (int v = 0; v < N; v++) tide[v] += tideRate[v] * (0.3f + m.evolve);
        int n = 0;
        if ((barCount & 3) == 0) {                                 // phrase boundary
            n = (int)(m.evolve * m.evolve * 4.f + rng.uni ());           // 0.35 -> a change about every other phrase
            if ((barCount & 15) == 0 && m.evolve > 0.15f) n += 1 + (int)(m.evolve * 3.f);   // bigger step every 16 bars
        } else if (m.evolve > 0.75f && rng.uni () < (m.evolve - 0.75f) * 2.f) n = 1;   // restless settings also move mid-phrase
        for (int i = 0; i < n; i++) evolveOp (m);
        // Bar B is derived again from the changed bar A.
        if (n > 0) makeB (m);
    }

    // ---------------------------------------------------------------- playback helpers
    // Called once per 16th by the Generator's step().
    void advanceStep () { gstep++; }

    // Strength of voice v on this step and the cell it was read from.
    float cellAt (int v, int stepInBar, int& cell) const {
        // Polymetric voice: its position comes from the never-resetting step counter (rule 5).
        if (cyc[v] != 16) { cell = (int)(((gstep + shift[v]) % cyc[v] + cyc[v]) % cyc[v]); return pat[v][cell]; }
        // Voice that follows the bar: choose bar A or B by position in the phrase (rule 1). Bar 2 of the
        // phrase is A' = A with B's last beat (steps 12..15); bar 4 is B.
        const int ph = barCount & 3;
        const bool useB = ph == 3 || (ph == 1 && stepInBar >= 12);      // A A' A B
        cell = ((stepInBar + shift[v] + 16) & 15) + (useB ? 16 : 0);
        return pat[v][cell];
    }
    // Rule 7: velocity multiplier for this step: loud on the cycle's first step, soft on the others.
    float accentAt (int v) const {
        if (!accPer[v]) return 1.f;
        return ((gstep + accPh[v]) % accPer[v]) == 0 ? 1.18f : 0.6f;
    }
    // Rule 10: the engines ask this before every Chaos deviation. One per bar is always allowed,
    // up to six at full Chaos.
    bool mayDeviate (const M& m) { if (devThisBar >= 1 + (int)(m.chaos * 5.f)) return false; devThisBar++; return true; }
    // Number of extra, faster notes a hit splits into (0 = none).
    int ratchet (int v, const M& m) {
        if (self ().role (v) != EUCLID) return 0;
        // Rule 9: only top voices, and only as often as Chaos x Complex allows. Mostly one extra note.
        if (rng.uni () >= m.chaos * (0.08f + 0.3f * m.complexity)) return 0;
        float r = rng.uni ();
        return r < 0.6f ? 1 : (r < 0.9f ? 2 : 3);
    }
};

} // namespace groove
