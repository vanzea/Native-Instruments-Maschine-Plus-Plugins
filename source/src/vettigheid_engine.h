// Vettigheid - half-time broken-beat groove generator (header only, no dependencies)
//
// A port of the browser page "Vettigheid generator" to a plug-in engine. The page builds a 4-bar
// loop (call, answer, call, answer with fill) from seven rules that were derived from an analysed
// reference loop. This file contains:
//
//   1. Pattern    the page's generate() function, ported line by line. The random generator and
//                 the order of every random draw are the same, so a seed gives the SAME groove
//                 here as on the page (checked against the page's own code, see tools/).
//   2. Evolution  new: small operations that re-apply one of the rules to the running groove,
//                 so it keeps changing while staying inside the same rule set.
//   3. Kit        the page's seven synthesized drums (Web Audio nodes rebuilt by hand).
//   4. Engine     follows the host clock and plays the pattern.
//
// THE RULES (from the page)
//   1. Anchors      clap on step 9 of every bar, long sub note on step 1. Never varied.
//   2. Sub call     hits drawn from a weight table: zero around the clap, high on the pickups
//                   (steps 4 and 8), highest in the "push zone" (steps 11, 13, 15, 16).
//   3. Sub answer   a copy of the call in which each hit may be dropped, moved or softened; the
//                   push zone is played softer; maybe a low note under the clap.
//   4. Tom shadow   in the call the tom doubles the sub in the push zone and bridges gaps; in the
//                   answer it lands on the one and picks from steps 4, 9 and 15.
//   5. Tops         ticks favour steps 5 to 8 (where the low end rests) and avoid steps the low
//                   drums use (Interlock). The two strongest become rims. The answer repeats them
//                   at half level.
//   6. Hats/shaker  open hats on the even 16ths of the call's push zone (one may flam late), one
//                   or two early in the answer; a ghost shaker on every 16th except the clap.
//   7. Fill/build   every 4th bar a rising tom roll right AFTER the downbeat; hat and shaker can
//                   be held back for the first 8 bars.
//
// Steps are numbered 1..16 in this text (as on the page) and 0..15 in the code.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>

namespace vettig {

// Voices in the page's order (top row of its grid first). NV = number of voices.
enum Voice { HAT = 0, GHOST, RIM, TICK, CLAP, TOM, SUB, NV };

// What the knobs control. The first five are the page's sliders (0..1).
struct Params {
    double density = 0.70;    // how many low hits and top ticks get drawn
    double sync = 0.50;       // tilts the sub from even 16ths to odd ones
    double lock = 0.85;       // Interlock: how strictly tops avoid steps the low drums use
    double vary = 0.35;       // how far the answer bar drifts from the call
    double fill = 0.60;       // tom roll after the downbeat of bar 4
    int    seed = 2015;       // the page's default seed
    int    tune = 0;          // root note of the sub in semitones from C2 (65.41 Hz), -12..+12 (the page's slider: -5..+7)
    bool   build = false;     // hat and shaker enter only after 8 bars
    // ---- new in the plug-in
    float  evolve = 0.35f;    // how much changes at each 4-bar phrase (0 = the loop never changes, as on the page)
    int    returnBars = 0;    // 0 = never; otherwise the groove snaps back to the seed's original every N bars
    float  volume = 0.7f;
    bool   freeRun = false;   // play without the host's transport
    float  level[NV] = {1, 1, 1, 1, 1, 1, 1};   // per-voice level (the page has on/off switches)
    float  subLen = 0.5f;     // length of the sub notes; 0.5 = as on the page (see Kit::hit)
    float  subRel = 0.5f;     // release (fall time) of the sub's envelope; 0.5 = as on the page
};

// ---------------------------------------------------------------------------------------------
// 1. PATTERN
// ---------------------------------------------------------------------------------------------

// The page's random generator ("mulberry32"), reproduced exactly: 32-bit integer arithmetic and a
// result in [0, 1) as a double. JavaScript's Math.imul is a 32-bit multiply, which is what
// uint32_t multiplication does in C++.
struct Rng {
    uint32_t a = 1;
    explicit Rng (uint32_t seed = 1) : a (seed) {}
    double operator() () {
        a += 0x6D2B79F5u;
        uint32_t t = (a ^ (a >> 15)) * (1u | a);
        t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
        return (double)(t ^ (t >> 14)) / 4294967296.0;
    }
};

// The page's pick(): k weighted draws WITHOUT replacement from a 16-entry weight table.
// Returns the number of picks written to out[]. A picked step's weight is set to zero so it
// cannot be drawn again; drawing stops early when no weight is left.
static inline int pick (Rng& r, const double* w, int k, int* out) {
    double ww[16]; for (int i = 0; i < 16; i++) ww[i] = w[i];
    int n = 0;
    for (int d = 0; d < k; d++) {
        double s = 0; for (int i = 0; i < 16; i++) s += ww[i];
        if (s < 1e-9) break;
        double x = r () * s; int c = 15;
        for (int i = 0; i < 16; i++) { x -= ww[i]; if (x <= 0 && ww[i] > 0) { c = i; break; } }
        out[n++] = c; ww[c] = 0;
    }
    return n;
}

// The weight tables, taken from the measured loop (see the table on the page).
static const double SUBW[16] = {0, 0, .1, .5, .1, 0, 0, .7, 0, 0, .9, .15, 1, .2, .7, .5};   // sub: pickups and push zone
static const double TOPW[16] = {.8, 0, .2, .05, .5, .9, .15, .8, 0, .1, .05, .1, .3, .05, .5, .05};   // tops: steps 5..8

// The groove: one call bar (A) and one answer bar (B) per voice, plus the fill for bar 4.
// A value is a velocity 0..1; 0 = no hit.
struct Groove {
    double subA[16], subB[16], pitchB[16];      // pitchB: semitone offset of a sub note in the answer (-4 under the clap)
    double tomA[16], tomB[16];
    double rimA[16], tickA[16], tickB[16];
    double hatA[16], hatB[16], flamA[16];        // flamA: how late (in steps) a hat in the call is played
    double gh[16], clap[16];                     // shaker ghosts and the clap, the same in every bar
    double fillTom[16], fillSub[16];             // bar 4 only: 0 = keep what the answer bar has
    double tomNote[64];                          // tom pitch per step of the 4-bar loop, in semitones
    double w[16];                                // the sub weight table after the Syncopation tilt
};

class Pattern {
public:
    Groove g, seedGroove;     // the running groove, and the untouched one the seed produced
    Rng evo;                  // separate random stream for evolution, so it never disturbs the seed's draws
    int opsDone = 0;          // counts evolution operations (for tests)

    // The three velocity tiers the analysis found: accents, mediums, ghosts.
    static double acc (Rng& r) { return .85 + .15 * r (); }
    static double med (Rng& r) { return .42 + .18 * r (); }
    static double gho (Rng& r) { return .15 + .1 * r (); }

    // ---- rule 2: the sub's call bar
    static void subCall (Groove& g, Rng& r, const Params& P) {
        for (int s = 0; s < 16; s++) g.w[s] = SUBW[s] * ((s % 2) ? (.4 + 1.2 * P.sync) : (1.3 - .6 * P.sync));   // odd index = even-numbered step
        memset (g.subA, 0, sizeof (g.subA));
        g.subA[0] = acc (r);                                         // anchor: the long note on the one
        int p[16]; int n = pick (r, g.w, (int)std::floor (2 + 5 * P.density + 0.5), p);
        for (int i = 0; i < n; i++) g.subA[p[i]] = SUBW[p[i]] >= .7 ? (.7 + .3 * r ()) : (.3 + .2 * r ());   // strong steps get strong hits
    }
    // ---- rule 3: the sub's answer bar, derived from the call
    static void subAnswer (Groove& g, Rng& r, const Params& P) {
        memcpy (g.subB, g.subA, sizeof (g.subB)); memset (g.pitchB, 0, sizeof (g.pitchB));
        for (int i = 1; i < 16; i++) if (g.subB[i] != 0 && r () < P.vary) {
            double a = r ();
            if (a < .4) g.subB[i] = 0;                                // drop the hit
            else if (a < .75) {                                       // move it to a free step, by the same weights
                double fr[16]; for (int s = 0; s < 16; s++) fr[s] = g.subB[s] != 0 ? 0 : g.w[s];
                int to[1]; if (pick (r, fr, 1, to)) { g.subB[to[0]] = g.subB[i]; g.subB[i] = 0; }
            } else g.subB[i] = med (r);                               // or play it at medium level
        }
        for (int i = 10; i < 16; i++) g.subB[i] *= .75;               // the answer's push zone is softer
        g.subB[0] = acc (r);
        if (r () < .6) { g.subB[8] = .3 + .1 * r (); g.pitchB[8] = -4; }   // the soft low note under the clap
    }
    // ---- rule 4: the tom shadows the sub
    static void tomShadow (Groove& g, Rng& r) {
        memset (g.tomA, 0, sizeof (g.tomA)); memset (g.tomB, 0, sizeof (g.tomB));
        for (int i = 10; i < 16; i++) if (g.subA[i] != 0 && r () < .85) g.tomA[i] = std::min (1.0, g.subA[i] * .95);   // double the sub
        for (int i = 11; i < 15; i++) if (g.tomA[i] == 0 && g.tomA[i - 1] != 0 && g.tomA[i + 1] != 0 && r () < .6) g.tomA[i] = .35 + .15 * r ();   // bridge single gaps into runs
        g.tomB[0] = .8 + .15 * r ();
        if (r () < .5) g.tomB[3] = .35 + .1 * r ();
        if (r () < .8) g.tomB[8] = .55 + .15 * r ();
        if (r () < .8) g.tomB[14] = .55 + .15 * r ();
    }
    // The top weights after Interlock: wherever sub or tom play in the call, the weight is scaled down.
    static void topWeights (const Groove& g, const Params& P, double* tw) {
        for (int s = 0; s < 16; s++) tw[s] = s == 0 ? TOPW[s] : TOPW[s] * (1 - P.lock * ((g.subA[s] != 0 || g.tomA[s] != 0) ? 1 : 0));
    }
    static double tickVel (Rng& r, int s) { return (s >= 4 && s <= 7) ? (.3 + .1 * (s - 4) + .08 * r ()) : (.25 + .2 * r ()); }   // ramps up toward the clap
    // The answer plays the call's tops at half level, without rims (a rim becomes a tick at 0.25).
    static void answerTops (Groove& g) {
        memset (g.tickB, 0, sizeof (g.tickB));
        for (int i = 1; i < 16; i++) { double v = g.tickA[i] != 0 ? g.tickA[i] : (g.rimA[i] != 0 ? .5 : 0); if (v != 0) g.tickB[i] = v * .5; }
    }
    // ---- rule 5: tops by complement
    static void tops (Groove& g, Rng& r, const Params& P) {
        double tw[16]; topWeights (g, P, tw);
        int p[16]; int n = pick (r, tw, (int)std::floor (2 + 5 * P.density + 0.5), p);
        memset (g.rimA, 0, sizeof (g.rimA)); memset (g.tickA, 0, sizeof (g.tickA));
        std::stable_sort (p, p + n, [] (int a, int b) { return TOPW[a] > TOPW[b]; });   // strongest positions first (stable, like JavaScript's sort)
        int nr = 0;
        for (int i = 0; i < n; i++) {
            int s = p[i];
            if (TOPW[s] >= .8 && nr < 2) { g.rimA[s] = acc (r); nr++; }   // the two strongest become rims
            else g.tickA[s] = tickVel (r, s);
        }
        answerTops (g);
    }
    // ---- rule 6: open hats (and, on the first build only, the shaker)
    static void hats (Groove& g, Rng& r) {
        memset (g.hatA, 0, sizeof (g.hatA)); memset (g.hatB, 0, sizeof (g.hatB)); memset (g.flamA, 0, sizeof (g.flamA));
        double hw[16] = {0}; hw[10] = .3; hw[12] = 1; hw[14] = .8;       // even 16ths of the push zone
        int p[16]; int n = pick (r, hw, 2, p);
        for (int i = 0; i < n; i++) g.hatA[p[i]] = acc (r);
        if (g.hatA[14] != 0 && r () < .7) { g.hatA[15] = .22; g.flamA[15] = .75; }   // the late flam the analysis found
        double hb[16] = {0}; hb[2] = .3; hb[4] = .6; hb[6] = 1;
        int k = r () < .5 ? 1 : 2;                                      // drawn before the picks, as in the page
        n = pick (r, hb, k, p);
        for (int i = 0; i < n; i++) g.hatB[p[i]] = .55 + .15 * r ();
    }
    // ---- rule 7: the fill in bar 4 and the tom's notes
    static void fillAndNotes (Groove& g, Rng& r, const Params& P) {
        memset (g.fillTom, 0, sizeof (g.fillTom)); memset (g.fillSub, 0, sizeof (g.fillSub));
        for (int i = 1; i <= 5; i++) {
            if (r () < P.fill * .95) g.fillTom[i] = std::min (1.0, .3 + .13 * i);          // rising roll on steps 2..6
            if ((i == 2 || i >= 4) && r () < P.fill * .5) g.fillSub[i] = .4 + .1 * r ();
        }
        static const double notes[4] = {0, -2, -5, 3};
        for (int i = 0; i < 64; i++) g.tomNote[i] = notes[(int)std::floor (r () * 4)];
        for (int i = 49; i <= 53; i++) g.tomNote[i] = 5 - 2 * (i - 49);                      // the fill roll descends
    }

    // The page's generate(): all rules in order on one random stream.
    void generate (const Params& P) {
        Rng r ((uint32_t)P.seed);
        subCall (g, r, P);
        subAnswer (g, r, P);
        tomShadow (g, r);
        tops (g, r, P);
        hats (g, r);
        for (int i = 0; i < 16; i++) g.gh[i] = 0;
        for (int i = 0; i < 16; i++) if (i != 8) g.gh[i] = gho (r) * ((i % 2) ? 1.15 : .9);   // shaker on every 16th but the clap
        memset (g.clap, 0, sizeof (g.clap)); g.clap[8] = 1;                                   // anchor: the clap on beat 3
        fillAndNotes (g, r, P);
        seedGroove = g;
        evo = Rng ((uint32_t)P.seed * 2654435761u + 12345u);
        opsDone = 0;
    }

    // Velocity of a voice at a step of the 4-bar loop (bar 0..3, step 0..15), as the page assembles it:
    // bars 1 and 3 play the call, 2 and 4 the answer, and bar 4 gets the fill on top.
    double at (int voice, int bar, int s) const {
        const bool A = (bar % 2) == 0;
        switch (voice) {
        case SUB:   if (bar == 3 && g.fillSub[s] != 0) return g.fillSub[s]; return A ? g.subA[s] : g.subB[s];
        case TOM:   if (bar == 3 && g.fillTom[s] != 0) return g.fillTom[s]; return A ? g.tomA[s] : g.tomB[s];
        case CLAP:  return g.clap[s];
        case TICK:  return A ? g.tickA[s] : g.tickB[s];
        case RIM:   return A ? g.rimA[s] : 0;
        case HAT:   return A ? g.hatA[s] : g.hatB[s];
        case GHOST: return g.gh[s];
        }
        return 0;
    }
    double subPitch (int bar, int s) const { return (bar % 2) ? g.pitchB[s] : 0; }
    double hatFlam (int bar, int s) const { return (bar % 2) ? 0 : g.flamA[s]; }

    // -----------------------------------------------------------------------------------------
    // 2. EVOLUTION (new in the plug-in)
    // Each operation changes one small thing by re-applying one of the page's rules, so the
    // groove stays inside the same rule set. The anchors (clap, sub on the one) are never touched.
    // -----------------------------------------------------------------------------------------

    // Move one sub hit of the call to another step, drawn from the same weight table. The answer,
    // the tom shadow and the tops follow, each by its own rule.
    bool opSubMove (const Params& P) {
        int cand[16], n = 0; for (int i = 1; i < 16; i++) if (g.subA[i] != 0) cand[n++] = i;
        if (!n) return false;
        int from = cand[(int)(evo () * n)];
        double fr[16]; for (int s = 0; s < 16; s++) fr[s] = g.subA[s] != 0 ? 0 : g.w[s];
        int to[1]; if (!pick (evo, fr, 1, to)) return false;
        const int t = to[0];
        g.subA[t] = SUBW[t] >= .7 ? (.7 + .3 * evo ()) : (.3 + .2 * evo ()); g.subA[from] = 0;
        if (g.subB[from] != 0 && g.pitchB[from] == 0) { g.subB[from] = 0; if (g.subB[t] == 0) g.subB[t] = g.subA[t] * (t >= 10 ? .75 : 1); }   // the answer copies the move
        if (from >= 10) g.tomA[from] = 0;                                                          // the tom's shadow moves along
        if (t >= 10 && evo () < .85) g.tomA[t] = std::min (1.0, g.subA[t] * .95);
        if ((g.tickA[t] != 0 || g.rimA[t] != 0) && evo () < P.lock) { g.tickA[t] = g.rimA[t] = 0; answerTops (g); }   // Interlock: tops make room
        return true;
    }
    // Move one tick of the call to another step, by the top weights (which include Interlock).
    bool opTopMove (const Params& P) {
        int cand[16], n = 0; for (int i = 1; i < 16; i++) if (g.tickA[i] != 0) cand[n++] = i;
        if (!n) return false;
        int from = cand[(int)(evo () * n)];
        double tw[16]; topWeights (g, P, tw);
        for (int s = 0; s < 16; s++) if (g.tickA[s] != 0 || g.rimA[s] != 0) tw[s] = 0;
        int to[1]; if (!pick (evo, tw, 1, to)) return false;
        g.tickA[from] = 0; g.tickA[to[0]] = tickVel (evo, to[0]);
        answerTops (g);
        return true;
    }
    // One evolution operation, chosen at random.
    void evolveOp (const Params& P) {
        double x = evo ();
        if (x < .30) opSubMove (P);                 // 30 %: a sub hit moves
        else if (x < .60) opTopMove (P);            // 30 %: a tick moves
        else if (x < .75) subAnswer (g, evo, P);    // 15 %: the answer bar is derived afresh from the call
        else if (x < .85) { tomShadow (g, evo); }   // 10 %: the tom shadows the sub afresh
        else hats (g, evo);                         // 15 %: new open hats
        opsDone++;
    }
    // Called at the start of every 4-bar phrase. phrase = how many phrases have been played.
    void evolvePhrase (const Params& P, int phrase) {
        if (P.returnBars > 0 && phrase > 0 && (phrase * 4) % P.returnBars == 0) { g = seedGroove; return; }   // Return: back to the seed's groove
        if (P.evolve <= 0.001f) return;
        int n = (int)(P.evolve * P.evolve * 4.f + evo ());              // 0 at low settings, up to four at full
        if ((phrase & 3) == 0 && P.evolve > 0.15f) n += 1;                 // every 16 bars at least one change
        for (int i = 0; i < n; i++) evolveOp (P);
        if (evo () < P.evolve * 1.5f) fillAndNotes (g, evo, P);           // the fill and the tom's notes are redrawn now and then (always above Evolve 67)
    }
};

// ---------------------------------------------------------------------------------------------
// 3. KIT - the page's drums. The page builds each hit from Web Audio nodes: an oscillator or a
//    looped noise buffer, a filter, and a gain node with an envelope. The same pieces by hand:
// ---------------------------------------------------------------------------------------------

// The page's env(): 2 ms linear attack to the peak, then an exponential fall to 0.0005 that ends
// "dec" seconds after the start. With a hold, the level stays at the peak until "hold", drops to
// 80 % and falls from there. After the fall the level stays at 0.0005 until the sound is stopped.
struct Env {
    double v = 0, peak = 0, k = 1, inc = 0; int n = 0, nAtk = 0, nHold = 0, nEnd = 0; bool held = false;
    void start (double pk, double dec, double hold, double sr) {
        peak = pk; v = 0; n = 0; held = hold > 0;
        nAtk = std::max (1, (int)(0.002 * sr)); inc = pk / nAtk;
        if (held) { nHold = (int)(hold * sr); nEnd = nHold + (int)(dec * sr); k = std::pow (0.0005 / (0.8 * pk), 1.0 / std::max (1.0, dec * sr)); }
        else { nHold = nAtk; nEnd = (int)(dec * sr); k = std::pow (0.0005 / pk, 1.0 / std::max (1.0, dec * sr - nAtk)); }
    }
    inline double tick () {
        if (n < nAtk) v += inc;                       // attack
        else if (n < nHold) v = peak;                 // hold (only with a hold time)
        else if (n == nHold && held) v = peak * 0.8;  // the drop at the end of the hold
        else if (n < nEnd) v *= k;                    // exponential fall
        else v = 0.0005;                              // floor until the sound stops
        n++; return v;
    }
};

// Biquad filter with the Web Audio (RBJ cookbook) coefficients. For low-pass and high-pass, Web
// Audio's Q is a resonance in decibels; for band-pass it is the usual Q with 0 dB peak gain.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    enum Type { LP, BP, HP };
    void set (Type t, double f, double q, double sr) {
        const double w = 6.283185307179586 * std::min (f, sr * 0.49) / sr, c = std::cos (w), s = std::sin (w);
        const double alpha = t == BP ? s / (2 * q) : s / (2 * std::pow (10.0, q / 20.0));
        const double a0 = 1 + alpha;
        if (t == LP) { b0 = (1 - c) / 2 / a0; b1 = (1 - c) / a0; b2 = b0; }
        else if (t == HP) { b0 = (1 + c) / 2 / a0; b1 = -(1 + c) / a0; b2 = b0; }
        else { b0 = alpha / a0; b1 = 0; b2 = -alpha / a0; }
        a1 = -2 * c / a0; a2 = (1 - alpha) / a0; z1 = z2 = 0;
    }
    inline double tick (double x) { double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

// One sounding piece: either a tone (sine or triangle with a pitch sweep) or filtered noise.
struct Grain {
    bool active = false, isTone = false, tri = false, toDrive = false, choked = false;
    int wait = 0, life = 0;          // samples until it starts, samples until it stops
    double ph = 0, f = 0, fEnd = 0, fMul = 1, chokeGain = 1;
    Biquad bq; Env env;
};

class Kit {
public:
    double sr = 44100;
    static const int kGrains = 48;
    Grain gr[kGrains];
    int lastSub = -1;                 // the grain of the last sub note, so the next one can cut it off
    uint32_t nz = 0x9E3779B9u;        // white noise (xorshift32)
    // compressor state
    double compEnv = 0;               // current gain reduction in dB
    void setSampleRate (double s) { sr = s; }
    void reset () { for (auto& g : gr) g.active = false; lastSub = -1; compEnv = 0; }

    Grain& alloc (int* index = nullptr) {
        int best = 0, bestLife = 1 << 30;
        for (int i = 0; i < kGrains; i++) { if (!gr[i].active) { best = i; break; } if (gr[i].life < bestLife) { bestLife = gr[i].life; best = i; } }   // free one, or the one closest to its end
        if (index) *index = best;
        if (best == lastSub) lastSub = -1;
        gr[best] = Grain (); gr[best].active = true;
        return gr[best];
    }
    // The page's tone(): oscillator from f0 gliding exponentially to f1 within "sweep" seconds.
    int tone (int wait, bool tri, double f0, double f1, double sweep, double peak, double dec, double hold, bool toDrive) {
        int idx; Grain& g = alloc (&idx);
        g.isTone = true; g.tri = tri; g.wait = wait; g.toDrive = toDrive;
        g.f = f0; g.fEnd = f1; g.fMul = std::pow (f1 / f0, 1.0 / std::max (1.0, sweep * sr));
        g.env.start (peak, dec, hold, sr); g.life = (int)((hold + dec + .05) * sr);
        return idx;
    }
    // The page's noise(): white noise through one filter, stopped hard after "dur" seconds.
    void noise (int wait, double dur, Biquad::Type type, double f, double q, double peak, double dec) {
        Grain& g = alloc ();
        g.wait = wait; g.bq.set (type, f, q, sr); g.env.start (peak, dec, 0, sr); g.life = (int)(dur * sr);
    }

    // Sub length and release, set by the engine from the SubLen and SubRel knobs.
    //   subHoldLong   how long the note on the one is held at full level, in 16th steps. The page
    //                 uses 4 steps x 0.8; the knob runs from 0 (no hold) over 4 (page) to 8 steps.
    //   subHoldShort  hold of all other sub notes, in steps. 0 on the page; above the knob's middle
    //                 they are held too, up to one step.
    //   subRelMul     multiplier on the envelope's fall time (0.22 s for the long note, 0.2 s for
    //                 the others): 0.25x .. 1x (page) .. 4x.
    double subHoldLong = 4.0, subHoldShort = 0.0, subRelMul = 1.0;
    void setSubShape (float len, float rel) {
        len = len < 0.f ? 0.f : (len > 1.f ? 1.f : len); rel = rel < 0.f ? 0.f : (rel > 1.f ? 1.f : rel);
        subHoldLong = 8.0 * len;
        subHoldShort = len > 0.5f ? (len - 0.5f) * 2.0 : 0.0;
        subRelMul = std::pow (4.0, 2.0 * rel - 1.0);
    }

    // Play one drum. delay = samples from now; the options are the ones the page passes along.
    // For the sub, stepSec > 0 marks the long note on the one and gives the length of a 16th step.
    void hit (int voice, int delay, double vel, double lenSec, double pitch, int tune, double note, double stepSec = 0) {
        auto ms = [&] (double sec) { return delay + (int)(sec * sr); };
        switch (voice) {
        case SUB: {   // tuned drum near 65 Hz: a sine dropping from 3.2x its pitch, through the drive; a new note cuts the old one
            const double f = 65.41 * std::pow (2.0, (tune + pitch) / 12.0);
            if (lastSub >= 0 && gr[lastSub].active) gr[lastSub].choked = true;
            // The page: hold = 4 steps x 0.8 and a 0.22 s fall for the long note; no hold and 0.2 s for the others.
            const bool longNote = lenSec > 0;
            const double stepLen = longNote ? lenSec / 4.0 : stepSec;                       // one 16th in seconds
            const double hold = (longNote ? subHoldLong : subHoldShort) * stepLen * .8;
            const double dec = (longNote ? .22 : .2) * subRelMul;
            lastSub = tone (delay, false, f * 3.2, f, .035, .4 * vel, dec, hold > 0.004 ? hold : 0, true);
            noise (delay, .02, Biquad::LP, 2500, .5, .12 * vel, .012);
        } break;
        case TOM: {
            const double ft = 150 * std::pow (2.0, note / 12.0);
            tone (delay, false, ft * 2.1, ft, .03, .55 * vel, .13, 0, false);
            noise (delay, .02, Biquad::BP, 900, 1, .3 * vel, .015);
        } break;
        case CLAP:   // three short bursts 11 ms apart, then a longer tail, plus a bright layer
            for (int k = 0; k < 3; k++) noise (ms (k * .011), .03, Biquad::BP, 1500, 1.2, 1.4 * vel, .014);
            noise (ms (.03), .3, Biquad::BP, 1700, .9, 1.5 * vel, .2);
            noise (delay, .2, Biquad::HP, 6000, .5, .5 * vel, .12);
            break;
        case RIM:
            tone (delay, true, 1850, 1800, .01, .7 * vel, .03, 0, false);
            noise (delay, .05, Biquad::BP, 4200, 2, 1.6 * vel, .03);
            break;
        case TICK:
            tone (delay, false, 820, 780, .01, .5 * vel, .03, 0, false);
            noise (delay, .05, Biquad::BP, 1150, 4, 2.2 * vel, .03);
            break;
        case HAT:   noise (delay, .2, Biquad::HP, 7500, .7, .8 * vel, .13); break;
        case GHOST: noise (delay, .04, Biquad::BP, 5200, 1.5, .7 * vel, .022); break;
        }
    }

    // Render one sample of the whole kit (mono, as on the page).
    inline double tick () {
        double dry = 0, drv = 0;
        const double chokeK = std::exp (-1.0 / (0.004 * sr));          // a cut-off sub note fades with a 4 ms time constant
        for (int i = 0; i < kGrains; i++) {
            Grain& g = gr[i];
            if (!g.active) continue;
            if (g.wait > 0) { g.wait--; continue; }
            double x;
            if (g.isTone) {
                g.ph += g.f / sr; if (g.ph >= 1) g.ph -= 1;
                if ((g.fMul < 1 && g.f > g.fEnd) || (g.fMul > 1 && g.f < g.fEnd)) g.f *= g.fMul;   // pitch sweep, then steady
                x = g.tri ? (4 * std::fabs (g.ph - 0.5) - 1) : std::sin (6.283185307179586 * g.ph);
            } else {
                nz ^= nz << 13; nz ^= nz >> 17; nz ^= nz << 5;
                x = g.bq.tick ((nz >> 8) * (2.0 / 16777216.0) - 1.0);
            }
            x *= g.env.tick ();
            if (g.choked) { g.chokeGain *= chokeK; x *= g.chokeGain; }
            if (g.toDrive) drv += x; else dry += x;
            if (--g.life <= 0 || (g.choked && g.chokeGain < 1e-4)) { g.active = false; if (i == lastSub) lastSub = -1; }
        }
        // the page's drive on the sub: tanh(2.2 x) / tanh(2.2)
        double x = dry + std::tanh (2.2 * drv) / 0.9757431300314515;
        // the page's bus compressor (threshold -10 dB, ratio 3, attack 4 ms, release 120 ms, soft knee
        // of 30 dB), rebuilt as a standard feed-forward design. It follows the same settings but is
        // not a sample-exact copy of the browser's compressor.
        const double level = 20.0 * std::log10 (std::fabs (x) + 1e-9), over = level + 10.0;
        double want = 0;
        if (over > 0) want = over < 30.0 ? (1.0 - 1.0 / 3.0) * over * over / 60.0 : (1.0 - 1.0 / 3.0) * (over - 15.0);
        const double coef = want > compEnv ? 1.0 - std::exp (-1.0 / (0.004 * sr)) : 1.0 - std::exp (-1.0 / (0.12 * sr));
        compEnv += (want - compEnv) * coef;
        return x * std::pow (10.0, -compEnv / 20.0) * 0.6;              // 0.6 = the page's output gain
    }
};

// ---------------------------------------------------------------------------------------------
// 4. ENGINE - follows the host's clock, steps through the 4-bar loop and plays the kit.
// ---------------------------------------------------------------------------------------------
class Engine {
public:
    Params p, built;          // current knob values, and the ones the running groove was generated from
    Pattern pat;
    Kit kit;
    double sr = 44100.0;
    // ppq = musical position in quarter notes, as hosts report it. freePpq is our own position when
    // Clock = Free; expectedPpq is where the next block should start if the host plays on linearly.
    double freePpq = 0.0, expectedPpq = -1e9;
    long long lastStep = -1;
    int stepsSinceBar = 0;
    int barCount = -1;        // bars played since the transport started (-1 = none yet)
    bool wasPlaying = false, inited = false;

    void setSampleRate (double s) { sr = s; kit.setSampleRate (s); }
    void reset () { lastStep = -1; stepsSinceBar = 0; expectedPpq = -1e9; freePpq = 0; wasPlaying = false; barCount = -1; kit.reset (); }
    // MIDI notes 36..42 play the drums by hand, in the order of the levels page (Sub first).
    void noteOn (int note, float velocity, int offset) {
        static const int order[NV] = {SUB, TOM, CLAP, TICK, RIM, HAT, GHOST};
        int i = note - 36;
        if (i >= 0 && i < NV) kit.hit (order[i], offset, velocity * p.level[order[i]], 0, 0, p.tune, 0);
    }
    // True when a knob that feeds the page's generate() has moved.
    bool genChanged () const { return p.density != built.density || p.sync != built.sync || p.lock != built.lock || p.vary != built.vary || p.fill != built.fill || p.seed != built.seed; }

    // Play one 16th step. offset = its sample position inside the current block. newBar is true when
    // this downbeat starts a new bar (false when a loop jump lands on a downbeat right after one).
    void playStep (int inBar, int offset, double stepSec, bool newBar) {
        if (barCount < 0) { barCount = 0; newBar = false; if (genChanged ()) { pat.generate (p); built = p; } }   // the very first step
        else if (inBar == 0 && newBar) {
            barCount++;
            // Like the page, a moved slider rebuilds the groove from the seed - here at the next bar line.
            if (genChanged ()) { pat.generate (p); built = p; }
            else if ((barCount & 3) == 0 && barCount > 0) pat.evolvePhrase (p, barCount >> 2);   // a new phrase: evolve
        }
        if (inBar > 15) return;                                // the pattern is in 4/4; extra steps of longer bars stay empty
        const int bar = barCount & 3;                          // which bar of the 4-bar loop
        const bool heldBack = p.build && barCount < 8;         // Build: hat and shaker wait 8 bars
        for (int v = 0; v < NV; v++) {
            double vel = pat.at (v, bar, inBar);
            if (vel == 0 || p.level[v] <= 0.001f) continue;
            if (heldBack && (v == HAT || v == GHOST)) continue;
            int delay = offset + (v == HAT ? (int)(pat.hatFlam (bar, inBar) * stepSec * sr) : 0);   // the late hat flam
            kit.hit (v, delay, vel * p.level[v], (v == SUB && inBar == 0) ? 4 * stepSec : 0,          // the sub on the one is a long note
                     pat.subPitch (bar, inBar), p.tune, pat.g.tomNote[bar * 16 + inBar], stepSec);
        }
    }

    // Render n samples. hostPlaying / hostPpq / tempo / time signature come from the host.
    void process (float* outL, float* outR, int n, bool hostPlaying, double hostPpq, double tempo, int tsNum = 4, int tsDen = 4) {
        if (tempo < 20.0 || tempo > 400.0) tempo = 122.0;
        const double ppqPerSample = tempo / (60.0 * sr);       // musical time per sample
        const double stepSec = 60.0 / tempo / 4.0;             // length of a 16th note in seconds
        bool playing = hostPlaying || p.freeRun;
        double ppq = hostPlaying ? hostPpq : freePpq;
        int stepsPerBar = (tsDen > 0) ? (tsNum * 16) / tsDen : 16;
        if (stepsPerBar < 1 || stepsPerBar > 64) stepsPerBar = 16;
        if (!inited) { pat.generate (p); built = p; inited = true; }
        kit.setSubShape (p.subLen, p.subRel);
        if (playing && !wasPlaying) { lastStep = -1; stepsSinceBar = 0; expectedPpq = -1e9; barCount = -1; if (!hostPlaying) freePpq = ppq = 0.0; }
        wasPlaying = playing;

        if (playing && ppq >= -1e-9) {
            // The position is not where the previous block ended: the host looped or jumped. Forget the
            // last step so that the step at the new position is played even if it has the same number.
            if (std::fabs (ppq - expectedPpq) > 0.01) lastStep = -1;
            const double end = ppq + n * ppqPerSample;
            long long sIdx = (long long)std::ceil (ppq * 4.0 - 1e-7);
            while (sIdx * 0.25 < end - 1e-9) {                  // every 16th-note boundary inside this block
                if (sIdx != lastStep) {
                    int off = (int)((sIdx * 0.25 - ppq) / ppqPerSample);
                    if (off < 0) off = 0;
                    if (off >= n) off = n - 1;
                    int inBar = (int)(sIdx % stepsPerBar);
                    stepsSinceBar++;
                    // Maschine loops short patterns, so the same downbeat comes round again and again. Bars
                    // are counted here, not read from the host, so the 4-bar form and the evolution keep
                    // going. The guard stops a double count when a loop jump lands right after a downbeat.
                    const bool newBar = inBar == 0 && stepsSinceBar > stepsPerBar / 2;
                    if (newBar) stepsSinceBar = 0;
                    playStep (inBar, off, stepSec, newBar);
                    lastStep = sIdx;
                }
                sIdx++;
            }
            expectedPpq = end;
            if (!hostPlaying) freePpq = end;
        } else expectedPpq = -1e9;

        const float vol = p.volume * p.volume * 1.3f;           // squared for a natural knob feel; 70 % is about two thirds of the page's level
        for (int i = 0; i < n; i++) {
            float x = (float)kit.tick () * vol;
            // soft limiter: transparent below 0.75, rounds off what goes above
            float a = std::fabs (x);
            if (a > 0.75f) { float y = 0.75f + 0.25f * std::tanh ((a - 0.75f) / 0.25f); x = x < 0.f ? -y : y; }
            outL[i] = outR[i] = x;                              // mono, as on the page
        }
    }
};

} // namespace vettig
