// Kelder - drum machine for minimal, dub-flavoured tech house (header only)
//
// THE IDEA
// Eight TR-808 style voices, each with its own Euclidean sequencer, going through a tape echo and a dark
// chamber. Four on the floor is simply the kick's sequencer at 4 hits in 16 steps.
//
// WHERE THE RULES COME FROM (read December 2026)
//   - luketyler.xyz/blog/techno-drum-patterns: dub techno at 118-124 BPM with 54-58 % swing; kick on every
//     beat, a rim instead of the clap on 2 and 4 with a ghost on the last 16th, closed hat on the off-beats
//     with soft ghosts, one open hat leading into the next bar; rim and hats into a long, dark echo.
//   - stepatlas.eu/en/techno/dub: a shaker at half velocity on all steps the hat leaves free.
//   - myloops.net (tech house drums): layers in dialogue instead of one busy hat line; kick stays
//     straight; clap slightly late.
//   - G. Toussaint, "The Euclidean Algorithm Generates Traditional Musical Rhythms" (2005): hits spread as
//     evenly as possible. E(3,8) is the tresillo, E(5,16) the bossa nova necklace.
//   - K.J. Werner, J.S. Abel, J.O. Smith, "The TR-808 Cymbal" (2014): six square waves at 205, 304, 370,
//     523, 540 and 800 Hz, band-passes at 3440 and 7100 Hz, a high-pass that resonates near 10.5 kHz.
// The kick is the 808 model of Diep (diep_engine.h). The other voices follow the way the 808 makes them, not
// its circuits part by part.
//
// HOW IT IS BUILT
//   Seq      which voice plays when, and how loud
//   Voices   the eight sounds
//   Space    echo and chamber
//   Engine   clock, mixer, ducking, filter
#pragma once
#include "diep_engine.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace kelder {
static const double kPi = 3.14159265358979323846;
enum Voice { KICK, CHAT, OHAT, SHAKER, RIM, CLAP, CONGA, TIK, NV };       // MIDI notes 36..43

// ================================================================== parameters
// Eight per page. On pages 2 to 8 a column is always the same voice.
enum Id {
    pGroove, pKick, pDensity, pVary, pFill, pSwing, pAccent, pVolume,                    // 1: groove
    pLevel, pHits = pLevel + NV, pSteps = pHits + NV, pRotate = pSteps + NV,             // 2-5
    pTune = pRotate + NV, pDecay = pTune + NV, pSend = pDecay + NV,                      // 6-8
    pPunch = pSend + NV, pDive, pClick, pKickDrive, pDuck, pDuckTime, pDrift, pDust,     // 9: kick and feel
    pEchoTime, pFeedback, pEchoTone, pEchoLevel, pWobble, pChamber, pSize, pWidth,       // 10: dub
    pFilter, pReso, pCrunch, pGlue, pChoke, pReset, pSeed, pClock,                       // 11: bus and clock
    kNumParams };
enum Curve { LIN, LOG, INT, LIST };
struct Def { const char* name; double lo, hi, def; const char* unit; Curve curve; };
static const Def kDefs[kNumParams] = {
    {"Groove", 0, 13, 0, "", LIST}, {"KickMode", 0, 2, 0, "On|Mute|Ghost", LIST}, {"Density", 0, 100, 50, "%", LIN}, {"Vary", 0, 100, 25, "%", LIN},
    {"Fill", 0, 100, 35, "%", LIN}, {"Swing", 50, 75, 56, "%", LIN}, {"Accent", 0, 100, 60, "%", LIN}, {"Volume", -40, 6, -4, "dB", LIN},
    // page 2: level
    {"Kick", 0, 100, 70, "%", LIN}, {"ClosedHat", 0, 100, 70, "%", LIN}, {"OpenHat", 0, 100, 60, "%", LIN}, {"Shaker", 0, 100, 55, "%", LIN},
    {"Rim", 0, 100, 70, "%", LIN}, {"Clap", 0, 100, 0, "%", LIN}, {"Conga", 0, 100, 0, "%", LIN}, {"Tik", 0, 100, 0, "%", LIN},
    // page 3: hits
    {"Kick Hits", 0, 16, 4, "", INT}, {"CH Hits", 0, 16, 4, "", INT}, {"OH Hits", 0, 16, 1, "", INT}, {"Shk Hits", 0, 16, 12, "", INT},
    {"Rim Hits", 0, 16, 2, "", INT}, {"Clap Hits", 0, 16, 2, "", INT}, {"Cga Hits", 0, 16, 5, "", INT}, {"Tik Hits", 0, 16, 3, "", INT},
    // page 4: steps
    {"Kick Steps", 1, 16, 16, "", INT}, {"CH Steps", 1, 16, 16, "", INT}, {"OH Steps", 1, 16, 16, "", INT}, {"Shk Steps", 1, 16, 16, "", INT},
    {"Rim Steps", 1, 16, 16, "", INT}, {"Clap Steps", 1, 16, 16, "", INT}, {"Cga Steps", 1, 16, 16, "", INT}, {"Tik Steps", 1, 16, 16, "", INT},
    // page 5: rotate
    {"Kick Rot", 0, 15, 0, "", INT}, {"CH Rot", 0, 15, 2, "", INT}, {"OH Rot", 0, 15, 14, "", INT}, {"Shk Rot", 0, 15, 1, "", INT},
    {"Rim Rot", 0, 15, 4, "", INT}, {"Clap Rot", 0, 15, 4, "", INT}, {"Cga Rot", 0, 15, 3, "", INT}, {"Tik Rot", 0, 15, 1, "", INT},
    // page 6: tune
    {"Kick Tune", -12, 12, 0, "st", LIN}, {"CH Tune", -12, 12, 0, "st", LIN}, {"OH Tune", -12, 12, 0, "st", LIN}, {"Shk Tune", -12, 12, 0, "st", LIN},
    {"Rim Tune", -12, 12, 0, "st", LIN}, {"Clap Tune", -12, 12, 0, "st", LIN}, {"Cga Tune", -12, 12, 0, "st", LIN}, {"Tik Tune", -12, 12, 0, "st", LIN},
    // page 7: decay (time to -60 dB)
    {"Kick Dec", .1, 4, .65, "s", LOG}, {"CH Decay", .02, .4, .07, "s", LOG}, {"OH Decay", .08, 2, .38, "s", LOG}, {"Shk Decay", .02, .4, .07, "s", LOG},
    {"Rim Decay", .01, .3, .045, "s", LOG}, {"Clap Dec", .05, 1.5, .3, "s", LOG}, {"Cga Decay", .05, 1.5, .28, "s", LOG}, {"Tik Decay", .004, .2, .022, "s", LOG},
    // page 8: echo send
    {"Kick Echo", 0, 100, 0, "%", LIN}, {"CH Echo", 0, 100, 10, "%", LIN}, {"OH Echo", 0, 100, 20, "%", LIN}, {"Shk Echo", 0, 100, 5, "%", LIN},
    {"Rim Echo", 0, 100, 50, "%", LIN}, {"Clap Echo", 0, 100, 35, "%", LIN}, {"Cga Echo", 0, 100, 35, "%", LIN}, {"Tik Echo", 0, 100, 40, "%", LIN},
    // page 9
    {"Punch", 0, 36, 14, "st", LIN}, {"Dive", 1, 60, 7, "ms", LOG}, {"Click", 0, 100, 18, "%", LIN}, {"KickDrive", 0, 100, 12, "%", LIN},
    {"Duck", 0, 100, 35, "%", LIN}, {"DuckTime", 40, 500, 160, "ms", LOG}, {"Drift", 0, 100, 30, "%", LIN}, {"Dust", 0, 100, 10, "%", LIN},
    // page 10
    {"EchoTime", 0, 7, 2, "1/16|1/8|3/16|1/4|5/16|3/8|1/2|1/8T", LIST}, {"Feedback", 0, 110, 52, "%", LIN}, {"EchoTone", 300, 9000, 2200, "Hz", LOG}, {"EchoLevel", 0, 100, 50, "%", LIN},
    {"Wobble", 0, 100, 25, "%", LIN}, {"Chamber", 0, 100, 30, "%", LIN}, {"Size", 0, 100, 50, "%", LIN}, {"Width", 0, 100, 60, "%", LIN},
    // page 11
    {"Filter", -100, 100, 0, "", LIN}, {"Reso", 0, 100, 15, "%", LIN}, {"Crunch", 0, 100, 0, "%", LIN}, {"Glue", 0, 100, 30, "%", LIN},
    {"Choke", 0, 1, 1, "Off|On", LIST}, {"Reset", 0, 4, 0, "Never|1 bar|2 bars|4 bars|8 bars", LIST}, {"Seed", 1, 64, 1, "", INT}, {"Clock", 0, 1, 0, "Host|Free", LIST},
};
inline double toPlain (int id, double n) {
    const Def& d = kDefs[id]; n = std::min (1.0, std::max (0.0, n));
    if (d.curve == LIST || d.curve == INT) return d.lo + std::floor (n * (d.hi - d.lo) + .5);
    return d.curve == LOG ? d.lo * std::pow (d.hi / d.lo, n) : d.lo + (d.hi - d.lo) * n;
}
inline double toNorm (int id, double v) { const Def& d = kDefs[id]; return d.curve == LOG ? std::log (v / d.lo) / std::log (d.hi / d.lo) : (v - d.lo) / (d.hi - d.lo); }

// ================================================================== grooves
// A groove is the defaults above plus these changes. It leaves the Kick switch, Volume and Clock alone.
struct Change { int id; double v; };
struct Groove { const char* name; Change c[44]; };      // a list ends at {-1, 0}
#define LANE(v, level, hits, steps, rot) {pLevel + v, level}, {pHits + v, hits}, {pSteps + v, steps}, {pRotate + v, rot}
#define OFF(v) {pLevel + v, 0}
static const int kNumGrooves = 14;
static const Groove kGrooves[kNumGrooves] = {
    // the dub techno pattern of the sources: rim on 2 and 4, hats between the beats, one open hat at the end
    {"Dub house", {{-1, 0}}},
    // clap on 2 and 4 far back in the room, hiss, long echoes
    {"Basement", {OFF (RIM), LANE (CLAP, 50, 2, 16, 4), LANE (OHAT, 45, 4, 16, 2), LANE (CHAT, 45, 7, 16, 1), LANE (TIK, 45, 3, 16, 3), OFF (SHAKER), {pSwing, 53}, {pEchoTone, 1300}, {pFeedback, 68}, {pChamber, 50}, {pSize, 75}, {pDust, 35}, {pSend + CLAP, 60}, {pTune + CLAP, -4}, {pDecay + KICK, .8}, {pClick, 6}, {-1, 0}}},
    // no backbeat; the rim circles around the beat and the echo makes the rest
    {"Hypnotic", {LANE (RIM, 65, 3, 16, 3), LANE (OHAT, 0, 1, 16, 14), LANE (SHAKER, 40, 16, 16, 0), LANE (TIK, 45, 5, 16, 1), {pSend + RIM, 75}, {pFeedback, 66}, {pSwing, 54}, {-1, 0}}},
    // tech house: clap, off-beat open hats, percussion for the bounce
    {"Rolling", {LANE (CLAP, 65, 2, 16, 4), LANE (RIM, 45, 2, 8, 3), LANE (OHAT, 55, 4, 16, 2), LANE (CHAT, 40, 8, 16, 1), LANE (CONGA, 60, 5, 16, 3), {pChoke, 0}, {pSwing, 56}, {pChamber, 15}, {pEchoLevel, 30}, {pSend + RIM, 25}, {-1, 0}}},
    {"Tresillo", {LANE (RIM, 65, 3, 8, 0), LANE (CONGA, 50, 5, 16, 2), LANE (CLAP, 40, 2, 16, 4), {pSwing, 55}, {-1, 0}}},
    {"Bossa deep", {LANE (RIM, 70, 5, 16, 0), LANE (CONGA, 55, 3, 16, 7), LANE (SHAKER, 55, 16, 16, 0), {pSwing, 57}, {pTune + RIM, -3}, {-1, 0}}},
    {"Samba hats", {LANE (CHAT, 65, 7, 16, 0), LANE (CLAP, 50, 2, 16, 4), OFF (RIM), LANE (CONGA, 50, 3, 8, 1), {pSwing, 58}, {-1, 0}}},
    // loops of 7 and 5 steps against the bar: it takes many bars before everything repeats
    {"Seven five", {LANE (TIK, 60, 3, 7, 0), LANE (RIM, 55, 2, 5, 3), LANE (SHAKER, 35, 16, 16, 0), LANE (OHAT, 40, 1, 16, 14), {pSwing, 53}, {pVary, 15}, {-1, 0}}},
    {"Twelve", {LANE (CONGA, 60, 5, 12, 0), LANE (CHAT, 60, 4, 16, 2), LANE (TIK, 45, 2, 6, 1), LANE (RIM, 50, 2, 16, 4), {pSwing, 55}, {-1, 0}}},
    {"Stripped", {OFF (OHAT), OFF (SHAKER), OFF (RIM), LANE (CLAP, 60, 1, 16, 12), LANE (TIK, 45, 1, 16, 11), {pVary, 10}, {pFill, 20}, {pSend + CLAP, 60}, {pFeedback, 60}, {pDust, 20}, {-1, 0}}},
    {"Loft", {LANE (CLAP, 70, 2, 16, 4), LANE (OHAT, 65, 4, 16, 2), LANE (CHAT, 45, 16, 16, 0), LANE (CONGA, 55, 7, 16, 1), LANE (RIM, 40, 3, 16, 3), {pChoke, 0}, {pSwing, 60}, {pKickDrive, 25}, {pClick, 30}, {pEchoLevel, 25}, {-1, 0}}},
    {"Rim in dub", {OFF (SHAKER), OFF (OHAT), LANE (RIM, 75, 1, 16, 7), LANE (TIK, 40, 2, 16, 3), LANE (CHAT, 50, 4, 16, 2), {pSend + RIM, 100}, {pFeedback, 78}, {pEchoLevel, 70}, {pEchoTime, 2}, {pEchoTone, 1700}, {pChamber, 45}, {pWobble, 45}, {-1, 0}}},
    {"Minimal tik", {LANE (TIK, 70, 7, 16, 1), LANE (RIM, 50, 2, 16, 7), LANE (SHAKER, 30, 16, 16, 0), LANE (CHAT, 60, 4, 16, 2), OFF (OHAT), {pSwing, 55}, {pDecay + KICK, .4}, {pDecay + CHAT, .04}, {pChamber, 12}, {pEchoLevel, 30}, {pCrunch, 20}, {-1, 0}}},
    // the one groove without four on the floor
    {"Broken", {LANE (KICK, 70, 5, 16, 0), LANE (CLAP, 60, 2, 16, 4), OFF (RIM), LANE (CHAT, 65, 9, 16, 2), LANE (CONGA, 50, 3, 16, 7), {pSwing, 58}, {-1, 0}}},
};
#undef LANE
#undef OFF
inline void grooveValues (int g, double* v) {      // fills v[0..kNumParams-1]; the caller skips what a groove leaves alone
    for (int i = 0; i < kNumParams; i++) v[i] = kDefs[i].def;
    for (const Change* c = kGrooves[g].c; c->id >= 0; c++) v[c->id] = c->v;
    v[pGroove] = g;
}
inline bool inGroove (int id) { return id != pGroove && id != pKick && id != pVolume && id != pClock && id != pSeed; }

// ================================================================== small tools
struct Rng {
    uint32_t s = 0x9E3779B9u;
    void seed (uint32_t v) { s = v ? v : 0x9E3779B9u; for (int i = 0; i < 4; i++) next (); }
    uint32_t next () { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    double uni () { return (next () >> 8) * (1.0 / 16777216.0); }
    double bi () { return uni () * 2 - 1; }
};
// A number from 0 to 1 that is always the same for the same place in the pattern.
inline double hash (uint32_t a, uint32_t b, uint32_t c) {
    uint32_t h = a * 374761393u + b * 668265263u + c * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; h ^= h >> 16; return (h >> 8) * (1.0 / 16777216.0);
}
// E(k, n) as Toussaint writes it, by Bjorklund's method: start with k groups [x] and n-k groups [.], and keep
// joining the smaller kind to the other until at most one is left over.
inline void euclid (int k, int n, bool* out) {
    for (int i = 0; i < n; i++) out[i] = false;
    if (k <= 0) return;
    if (k >= n) { for (int i = 0; i < n; i++) out[i] = true; return; }
    struct G { bool v[16]; int len; }; G a, b; a.v[0] = true; a.len = 1; b.v[0] = false; b.len = 1; int na = k, nb = n - k;
    while (nb > 1) {
        G j = a; for (int i = 0; i < b.len; i++) j.v[j.len++] = b.v[i];
        const int m = std::min (na, nb); if (na > nb) { b = a; nb = na - m; } else nb -= m;
        a = j; na = m;
    }
    int at = 0;
    for (int i = 0; i < na; i++) for (int q = 0; q < a.len; q++) out[at++] = a.v[q];
    for (int i = 0; i < nb; i++) for (int q = 0; q < b.len; q++) out[at++] = b.v[q];
}
struct Svf {        // state-variable filter: low, band and high-pass at once
    double g = .1, k = 1, a1 = 1, z1 = 0, z2 = 0, lp = 0, bp = 0, hp = 0;
    void set (double hz, double q, double sr) { g = std::tan (kPi * std::min (hz, sr * .45) / sr); k = 1 / q; a1 = 1 / (1 + g * (g + k)); }
    void run (double x) { hp = (x - (g + k) * z1 - z2) * a1; bp = g * hp + z1; z1 = g * hp + bp; lp = g * bp + z2; z2 = g * bp + lp; }
    void clear () { z1 = z2 = lp = bp = hp = 0; }
};

// ================================================================== the sequencer
struct Trig { int voice; double vel; int delay; int variant; double send; };     // send < 0: use the knob

class Seq {
public:
    // How strongly each step is played, 0..1, per kind of voice. Hats lean on the off-beat, the shaker on
    // what the hat leaves free, the percussion on the 16ths just before and after the beat.
    static double weight (int v, int b) {
        const int q = b & 3;       // 0 = on the beat, 2 = off-beat, 1 and 3 = the 16ths in between
        switch (v) {
            case KICK: return q == 0 ? 1 : .75;
            case CHAT: return q == 2 ? 1 : q == 0 ? .5 : .38;
            case OHAT: return q == 2 ? 1 : .7;
            case SHAKER: return q == 0 ? .62 : q == 2 ? 1 : b == 7 || b == 15 ? .72 : .5;
            case RIM: return b == 4 || b == 12 ? .9 : q == 3 ? 1 : q == 0 ? .7 : .8;
            case CLAP: return b == 12 ? 1 : .92;
            case CONGA: return q == 3 ? 1 : q == 2 ? .8 : q == 1 ? .6 : .7;
            default: return q == 1 || q == 3 ? 1 : .7;
        }
    }
    void start (long long hostStep) { count = hostStep & 15; bar = 0; for (Mut& m : mut) m = Mut (); }
    void reseed (int seed) { rng.seed ((uint32_t)seed * 2654435761u + 5u); }

    // One 16th. inBar = position in the host's bar; stepLen in samples. Returns the number of triggers.
    int step (int inBar, const double* p, double stepLen, double sr, Trig* out, int cap) {
        const int seed = (int)p[pSeed]; if (seed != lastSeed) { lastSeed = seed; reseed (seed); }
        inBar &= 15;
        const double vary = p[pVary] / 100, fill = p[pFill] / 100, dens = p[pDensity] / 100, acc = p[pAccent] / 100;
        if (inBar == 0) {
            if (counted) bar++;
            static const int every[5] = {0, 1, 2, 4, 8}; const int r = every[(int)p[pReset]];
            if (r && bar % r == 0) count = 0;
            if (bar % 4 == 0) for (int v = 1; v < NV; v++) mutate (v, p, vary);      // changes only at the start of a phrase
        }
        counted = true;
        const bool end4 = bar % 4 == 3, end8 = bar % 8 == 7;
        int n = 0;
        for (int v = 0; v < NV; v++) {
            const Mut& m = mut[v];
            const int len = (int)p[pSteps + v], hits = std::min (len, std::max (0, (int)p[pHits + v] + (p[pHits + v] > 0 ? m.hits : 0))), rot = (int)p[pRotate + v] + m.rot;
            bool pat[16]; euclid (hits, len, pat);
            // lengths that fit in a bar follow the bar; the others run on through it
            const long long at = 16 % len == 0 ? inBar : count; const int i = (int)(((at - rot) % len + len) % len);
            bool hit = pat[i]; double vel = 1 - acc * (1 - weight (v, inBar)); bool ghost = false;
            // Density under 50 % takes the least important hits away first, over 50 % it adds ghost notes.
            if (hit && v != KICK && dens < .5) { const double rank = .65 * weight (v, inBar) + .35 * hash (v, i, seed); if (rank < (.5 - dens) * 2.04 && !(v == CLAP && dens > .1)) hit = false; }
            const bool soft = v == CHAT || v == SHAKER || v == RIM || v == CONGA || v == TIK;
            if (!hit && soft && hits > 0) {
                const double more = std::max (0.0, dens - .5) * .9 + (m.ghosts ? .12 : 0);
                if (hash (v + 40 * m.ghosts, inBar, seed + 7) < more) { hit = ghost = true; }
            }
            if (m.rest && v != KICK) hit = false;
            double send = -1;
            // the source pattern's soft rim just before the bar line, every other bar
            if (v == RIM && !hit && hits == 2 && len == 16 && inBar == 15 && (bar & 1)) { hit = ghost = true; }
            // ---- fills: the end of every 4 bars, more at the end of every 8
            if (fill > 0 && end4 && inBar >= (end8 ? 10 : 13)) {
                const double h = hash (v + 100, inBar + 16 * (bar & 63), seed);
                if (v == KICK && end8 && inBar >= 12 && fill > .5) hit = false;                       // room before the one
                if (soft && !hit && hits > 0 && h < fill * (v == SHAKER ? .5 : .32)) { hit = true; ghost = true; vel = .5 + .5 * (inBar - 10) / 6.0; }
                if ((v == RIM || v == CLAP || v == TIK) && hit && h < fill * 1.2) send = 1;          // the dub throw: this one goes all the way into the echo
                if (v == OHAT && end8 && inBar == 14 && hits > 0) hit = true;
            }
            if (!hit) continue;
            if (ghost && vel == 1 - acc * (1 - weight (v, inBar))) vel *= .45;
            // ---- timing: swing on every second 16th, the clap a little late, and drift
            double delay = 0; if (inBar & 1) delay = (p[pSwing] / 50 - 1) * stepLen;
            const double drift = p[pDrift] / 100;
            if (v == CLAP) delay += .004 * sr;
            if (v != KICK) { delay += drift * .007 * sr * rng.uni (); vel *= 1 - drift * .22 * rng.uni (); }
            if (n < cap) out[n++] = {v, std::min (1.0, std::max (.05, vel)), (int)delay, (int)(hash (v + 200, i, seed) * 3), send};
        }
        // An open and a closed hat on the same step: only the open one plays, or Choke would cut it off at once.
        if (p[pChoke] > .5 && p[pLevel + OHAT] > 0) {
            bool open = false; for (int k = 0; k < n; k++) open |= out[k].voice == OHAT;
            if (open) { int w = 0; for (int k = 0; k < n; k++) if (out[k].voice != CHAT) out[w++] = out[k]; n = w; }
        }
        count++;
        return n;
    }
    long long count = 0; int bar = 0;
private:
    struct Mut { int hits = 0, rot = 0; int ghosts = 0; bool rest = false; };
    // One small change to a voice for the next four bars. Voices that carry the pulse (hits evenly on the
    // beat grid, such as off-beat hats) are never moved; they only get ghost notes. After four bars the
    // change is gone or replaced, so the groove keeps coming back to what the knobs say.
    void mutate (int v, const double* p, double vary) {
        mut[v] = Mut (); const double a = rng.uni (), b = rng.uni ();
        if (bar == 0 || a >= vary * .7) return;
        const int len = (int)p[pSteps + v], hits = (int)p[pHits + v]; if (hits <= 0) return;
        const bool pulse = v == CLAP || v == OHAT || (len % 4 == 0 && hits % (len / 4) == 0 && (int)p[pRotate + v] % 2 == 0);
        if (v == CLAP || v == OHAT) { mut[v].rest = vary > .5 && b < .3; return; }
        if (vary > .6 && b > .88) mut[v].rest = true;
        else if (pulse || b < .35) mut[v].ghosts = 1 + (int)(rng.uni () * 4);
        else if (b < .7) mut[v].rot = rng.uni () < .5 ? 1 : -1;
        else mut[v].hits = rng.uni () < .5 ? 1 : -1;
    }
    Mut mut[NV]; Rng rng; int lastSeed = -1; bool counted = false;
};

// ================================================================== the sounds (all but the kick)
class Voices {
public:
    void setSampleRate (double s) { sr = s; clear (); lastTune[1] = 99; }
    void clear () {
        for (V& v : vs) v = V (); for (Svf* f : {&hatBp, &hatHp, &hatHp2, &shHp, &shLp, &clBp, &clHp, &tkBp, &rimHp}) f->clear (); for (int i = 0; i < 6; i++) ph[i] = .13 * i;
    }
    // tune in semitones and decay in seconds, per voice
    void setup (const double* p) {
        for (int v = 1; v < NV; v++) { if (p[pTune + v] != lastTune[v]) { lastTune[v] = p[pTune + v]; ratio[v] = std::exp2 (lastTune[v] / 12); retune (v); } fall[v] = std::exp (-6.908 / (p[pDecay + v] * sr)); }
        choke = p[pChoke] > .5;
    }
    void trigger (int v, double vel, int variant) {
        V& x = vs[v]; x.vel = vel; x.t = 0; x.on = true; x.variant = variant; x.env = 1;
        if (v == CHAT && choke && vs[OHAT].on) vs[OHAT].cut = true;
        if (v == OHAT) x.cut = false;
        if (v == CONGA) { static const double hz[3] = {190, 280, 410}; x.w = 2 * kPi * hz[variant] * ratio[v] / sr; x.p1 = 0; }      // low, mid and high conga
        if (v == RIM) { x.p1 = x.p2 = 0; }
        if (v == TIK) { static const double hz[3] = {1500, 2700, 4300}; tkBp.set (hz[variant] * ratio[v], 6, sr); x.p1 = 0; x.w = 2 * kPi * hz[variant] * .5 * ratio[v] / sr; }
    }
    // One sample of every voice, into out[1..7].
    void tick (double* out) {
        for (int v = 1; v < NV; v++) out[v] = 0;
        const double noise = rng.bi ();
        // ---- hats: six square waves, band-pass, high-pass; closed and open share the metal, as on the 808
        V &c = vs[CHAT], &o = vs[OHAT];
        if (c.on || o.on) {
            double m = 0; static const double f[6] = {205.3, 304.4, 369.6, 522.7, 540, 800};
            const double r = o.on && !c.on ? ratio[OHAT] : ratio[CHAT];
            for (int i = 0; i < 6; i++) { const double d = f[i] * r * 1.0 / sr; ph[i] += d; ph[i] -= ph[i] >= 1; m += square (ph[i], d); }
            hatBp.run (m / 6 + noise * .06); hatHp.run (hatBp.bp * 1.6 + hatBp.hp * .35); hatHp2.run (hatHp.hp);
            const double metal = hatHp2.hp * 3.2;
            if (c.on) { c.env *= fall[CHAT]; out[CHAT] = metal * attack (c, .0004) * c.env * c.vel; end (c); }
            if (o.on) { o.env *= o.cut ? cutFall : fall[OHAT]; out[OHAT] = metal * attack (o, .0006) * o.env * o.vel; end (o); }
        }
        // ---- shaker: high noise that swells and falls; every second stroke is softer and rounder
        V& s = vs[SHAKER];
        if (s.on) { shHp.run (noise); shLp.run (shHp.hp); const double rise = s.variant == 1 ? .014 : .006; s.t += 1 / sr; const double a = s.t < rise ? s.t / rise : 1; if (s.t >= rise) s.env *= fall[SHAKER]; out[SHAKER] = shLp.lp * a * a * s.env * s.vel * 1.3; end (s); }
        // ---- rim: two short resonances (about 1670 and 455 Hz) pushed into clipping, then a high-pass
        V& r = vs[RIM];
        if (r.on) { r.env *= fall[RIM]; r.p1 += 2 * kPi * 1667 * ratio[RIM] / sr; r.p2 += 2 * kPi * 455 * ratio[RIM] / sr; r.t += 1 / sr; const double y = (std::sin (r.p1) * .8 + std::sin (r.p2) * .9) * r.env + noise * .25 * std::exp (-r.t * 2500); rimHp.run (std::tanh (y * 2.6) * r.vel); out[RIM] = rimHp.hp * .9 * std::min (1.0, r.env * 40); end (r); }
        // ---- clap: noise around 1 kHz, three quick bursts and a tail
        V& k = vs[CLAP];
        if (k.on) {
            k.t += 1 / sr; const double t = k.t; double e; if (t < .0105) e = std::exp (-t * 260); else if (t < .021) e = std::exp (-(t - .0105) * 260); else if (t < .0315) e = std::exp (-(t - .021) * 260) ; else { k.env *= fall[CLAP]; e = k.env * .75; }
            if (t < .0315) k.env = 1;
            clBp.run (noise); clHp.run (clBp.bp * 1.5 + noise * .1); out[CLAP] = clHp.hp * e * k.vel * 1.5; end (k); }
        // ---- conga: a sine that starts slightly sharp, a touch of skin noise
        V& g = vs[CONGA];
        if (g.on) { g.env *= fall[CONGA]; g.t += 1 / sr; g.p1 += g.w * (1 + .16 * std::exp (-g.t * 90) * (.5 + .5 * g.vel)); out[CONGA] = (std::tanh (std::sin (g.p1) * 1.35) * .85 * attack (g, 0) + noise * .12 * std::exp (-g.t * 700)) * g.env * g.vel; end (g); }
        // ---- tik: a grain of filtered noise with a tiny tone in it; three colours, spread over the steps
        V& i = vs[TIK];
        if (i.on) { i.env *= fall[TIK]; i.p1 += i.w; tkBp.run (noise * .8 + (i.t == 0 ? 4 : 0) + std::sin (i.p1 + 2 * std::sin (i.p1 * 1.41) * i.env) * .35); i.t += 1 / sr; out[TIK] = std::tanh (tkBp.bp * 1.4) * i.env * i.vel; end (i); }
    }
private:
    struct V { bool on = false, cut = false; double vel = 0, env = 0, t = 0, p1 = 0, p2 = 0, w = 0; int variant = 0; };
    static void end (V& v) { if (v.env < 1e-4) v.on = false; }
    double attack (V& v, double len) { v.t += len > 0 ? 1 / sr : 0; return len > 0 && v.t < len ? v.t / len : 1; }
    // square wave (48 % duty) with its corners rounded, so that it doesn't alias
    static double blep (double t, double d) { if (t < d) { t /= d; return t + t - t * t - 1; } if (t > 1 - d) { t = (t - 1) / d; return t * t + t + t + 1; } return 0; }
    static double square (double p, double d) { const double q = p + .52 >= 1 ? p + .52 - 1 : p + .52; return (p < .48 ? 1 : -1) + blep (p, d) - blep (q, d); }
    void retune (int v) {
        const double r = ratio[v];
        if (v == CHAT || v == OHAT) { const double q = std::sqrt (ratio[CHAT]); hatBp.set (7100 * q, 1.1, sr); hatHp.set (6800 * q, .8, sr); hatHp2.set (9000 * q, 1.5, sr); }
        if (v == SHAKER) { shHp.set (5200 * r, .9, sr); shLp.set (11500 * r, .7, sr); }
        if (v == RIM) rimHp.set (380 * r, .7, sr);
        if (v == CLAP) { clBp.set (1050 * r, 1.6, sr); clHp.set (520 * r, .7, sr); }
        cutFall = std::exp (-6.908 / (.02 * sr));
    }
    V vs[NV]; double sr = 48000, ph[6] = {}, ratio[NV] = {1, 1, 1, 1, 1, 1, 1, 1}, fall[NV] = {}, lastTune[NV] = {99, 99, 99, 99, 99, 99, 99, 99}, cutFall = .99; bool choke = true;
    Svf hatBp, hatHp, hatHp2, shHp, shLp, clBp, clHp, tkBp, rimHp; Rng rng;
};

// ================================================================== echo and chamber
class Space {
public:
    static const int kEcho = 1 << 19, kLine = 1 << 15;       // 2.7 s of echo at 192 kHz
    void setSampleRate (double s) { sr = s; clear (); }
    void clear () { std::memset (el, 0, sizeof el); std::memset (er, 0, sizeof er); std::memset (ln, 0, sizeof ln); w = 0; lp1 = lp2 = hpL = hpR = 0; for (double& d : damp) d = 0; time = -1; wob = 0; }
    double target = 24000, feedback = .5, tone = .2, wobble = 0, size = .5;
    // in: mono send. Echo comes out left and right, the chamber separately.
    void tick (double in, double& eL, double& eR, double& cL, double& cR) {
        // ---- tape echo: one long line that crosses from left to right. The time glides, as a tape
        // machine that changes speed; wobble moves it a little all the time.
        if (time < 0) time = target; time += (target - time) * 4 / sr;
        wob += 2 * kPi * .63 / sr; if (wob > 2 * kPi * 100) wob -= 2 * kPi * 100;
        const double d = std::min (kEcho - 8.0, std::max (4.0, time + wobble * sr * .0009 * (std::sin (wob) + .4 * std::sin (wob * 3.17))));
        const double a = read (el, kEcho, w, d), b = read (er, kEcho, w, d);
        // every pass loses highs and lows, and is squeezed a little by the tape
        lp1 += (a - lp1) * tone; lp2 += (b - lp2) * tone; hpL += (lp1 - hpL) * lowCut; hpR += (lp2 - hpR) * lowCut;
        const double x = lp1 - hpL, y = lp2 - hpR;
        el[w] = (float)std::tanh (in + y * feedback); er[w] = (float)std::tanh (x * (feedback > .02 ? 1 : 0) * std::min (1.0, feedback * 1.15));
        eL = x; eR = y;
        // ---- chamber: six lines that feed each other (Householder), darker every time round
        static const double base[6] = {.0297, .0371, .0411, .0437, .0533, .0617}; double o[6], sum = 0; const double scale = .55 + 1.1 * size, keep = .62 + .3 * size;
        for (int i = 0; i < 6; i++) { o[i] = read (ln[i], kLine, w & (kLine - 1), std::min (kLine - 8.0, base[i] * scale * sr)); damp[i] += (o[i] - damp[i]) * dampCoef; o[i] = damp[i]; sum += o[i]; }
        const double feed = in * .5 + (x + y) * .35;
        for (int i = 0; i < 6; i++) ln[i][w & (kLine - 1)] = (float)((o[i] - sum / 3) * keep + (i & 1 ? feed : -feed));
        cL = (o[0] - o[2] + o[4]) * .7; cR = (o[1] - o[3] + o[5]) * .7;
        w = (w + 1) & (kEcho - 1);
    }
    void prepare (double toneHz) { tone = 1 - std::exp (-2 * kPi * toneHz / sr); lowCut = 1 - std::exp (-2 * kPi * 180 / sr); dampCoef = 1 - std::exp (-2 * kPi * 3200 / sr); }
private:
    static double read (const float* b, int n, int w, double d) { double r = w - d; if (r < 0) r += n; const int i = (int)r; const double f = r - i; return b[i & (n - 1)] * (1 - f) + b[(i + 1) & (n - 1)] * f; }
    float el[kEcho], er[kEcho], ln[6][kLine]; int w = 0; double sr = 48000, lp1 = 0, lp2 = 0, hpL = 0, hpR = 0, damp[6] = {}, time = -1, wob = 0, lowCut = .02, dampCoef = .3;
};

// ================================================================== everything together
class Engine {
public:
    double p[kNumParams];
    Seq seq;
    Engine () { for (int i = 0; i < kNumParams; i++) p[i] = kDefs[i].def; setSampleRate (48000); }
    void setSampleRate (double s) { sr = s > 1000 ? s : 48000; kick.setSampleRate (sr); voices.setSampleRate (sr); space.setSampleRate (sr); reset (); }
    void reset () {
        nq = 0; lastStep = -1; freePpq = 0; expected = -1e9; wasPlaying = false; duckEnv = 0; lim = 0; crL = crR = 0; crPh = 0; fL.clear (); fR.clear (); for (double& x : sendNow) x = -1; space.clear (); voices.clear (); kick.reset (); smooth = false;
        dustLp = dustHp = crackle = 0;
    }
    // A pad or key plays a voice by hand. The Kick switch only silences the pattern, not your own playing.
    void noteOn (int note, double vel, int at) { const int v = note - 36; if (v >= 0 && v < NV) push ({v, vel, std::max (0, at), (note + at) % 3, -1}, true); }

    void process (float* L, float* R, int n, bool hostPlaying, double hostPpq, double tempo, int num = 4, int den = 4) {
        if (!(tempo >= 20 && tempo <= 400)) tempo = 120;
        const double perSample = tempo / (60 * sr), stepLen = .25 / perSample; int perBar = den > 0 ? num * 16 / den : 16; if (perBar < 1 || perBar > 64) perBar = 16;
        const bool freeRun = p[pClock] > .5, playing = hostPlaying || freeRun;
        // ---- clock: find the 16ths that fall in this block
        if (playing && !wasPlaying) { lastStep = -1; expected = -1e9; if (!hostPlaying) freePpq = 0; const double at = hostPlaying ? hostPpq : 0; seq = Seq (); seq.start ((long long)std::ceil (std::max (0.0, at) * 4 - 1e-7) % perBar); }
        if (!playing && wasPlaying) nq = 0;          // swung notes still waiting are dropped
        wasPlaying = playing;
        double ppq = hostPlaying ? hostPpq : freePpq;
        if (playing && ppq >= -1e-9) {
            if (std::fabs (ppq - expected) > .01) lastStep = -1;      // the host looped or jumped
            const double end = ppq + n * perSample;
            for (long long i = (long long)std::ceil (ppq * 4 - 1e-7); i * .25 < end - 1e-9; i++) {
                if (i == lastStep) continue;
                lastStep = i;
                const int off = std::min (n - 1, std::max (0, (int)((i * .25 - ppq) / perSample)));
                Trig t[NV]; const int c = seq.step ((int)(i % perBar), p, stepLen, sr, t, NV);
                for (int k = 0; k < c; k++) { t[k].delay += off; push (t[k], false); }
            }
            expected = end; if (!hostPlaying) freePpq = end;
        } else expected = -1e9;

        // ---- read the knobs
        voices.setup (p);
        kick.p[diep::pGate] = 1; kick.p[diep::pTune] = p[pTune + KICK]; kick.p[diep::pGlide] = 0; kick.p[diep::pDecay] = p[pDecay + KICK]; kick.p[diep::pVolume] = 0; kick.p[diep::pVelLevel] = 70;
        kick.p[diep::pPunch] = p[pPunch]; kick.p[diep::pPunchTime] = p[pDive]; kick.p[diep::pSigh] = .4; kick.p[diep::pClick] = p[pClick]; kick.p[diep::pClickTone] = 1800;
        kick.p[diep::pDrive] = p[pKickDrive]; kick.p[diep::pDirt] = 55; kick.p[diep::pSquash] = p[pKickDrive] * .7; kick.p[diep::pEdge] = 1800; kick.p[diep::pBias] = 25;
        static const double times[8] = {1, 2, 3, 4, 5, 6, 8, 4 / 3.0}; space.target = std::min (2.6 * std::min (sr, 192000.0), times[(int)p[pEchoTime]] * stepLen);
        space.feedback = p[pFeedback] / 100; space.wobble = p[pWobble] / 100; space.size = p[pSize] / 100; space.prepare (p[pEchoTone]);
        static const double full[NV] = {.95, .44, .38, .38, .48, .70, .60, .52};       // balance of the voices at Level 70 %
        double tl[NV], ts[NV]; for (int v = 0; v < NV; v++) { tl[v] = full[v] * sq (p[pLevel + v] / 70); ts[v] = sq (p[pSend + v] / 100) * 1.4; }
        const double tVol = p[pVolume] <= -39.9 ? 0 : std::pow (10, p[pVolume] / 20), tEcho = sq (p[pEchoLevel] / 100) * 2.6, tCh = sq (p[pChamber] / 100) * 2.2, tDust = p[pDust] / 100, glue = p[pGlue] / 100, width = p[pWidth] / 100;
        const double sm = smooth ? 1 - std::exp (-1 / (.008 * sr)) : 1; smooth = true;
        const double duckFall = std::exp (-1 / (p[pDuckTime] / 1000 * .45 * sr)), duckAmt = p[pDuck] / 100;
        const double drive = 1 + 2.2 * glue * glue, back = 1 / (1 + .55 * (drive - 1)), limRel = std::exp (-1 / (.1 * sr));
        // Filter: left of the middle a low-pass, right of it a high-pass, for everything but the kick
        const double f = p[pFilter]; const int mode = f < -1.5 ? -1 : f > 1.5 ? 1 : 0; const double hz = mode < 0 ? 18000 * std::pow (.008, -f / 100) : 25 * std::pow (260, f / 100), q = .7 + 6 * sq (p[pReso] / 100);
        fL.set (hz, q, sr); fR.set (hz, q, sr);
        const double crunch = p[pCrunch] / 100, crStep = std::min (1.0, (48000 * std::pow (.12, crunch)) / sr), crBits = std::exp2 (15 - 9.5 * crunch);
        static const double pan[NV] = {0, .35, -.3, .55, -.25, 0, .4, -.6};
        for (int k = 0; k < NV; k++) { panL[k] = 1 - std::max (0.0, pan[k] * width); panR[k] = 1 + std::min (0.0, pan[k] * width); }

        for (int done = 0; done < n;) {
            // the kick works in runs of samples; cut a run where the next trigger falls
            int run = std::min (n - done, (int)kRun);
            for (int k = 0; k < nq;) if (q_[k].delay <= 0) { play (q_[k]); q_[k] = q_[--nq]; } else { run = std::min (run, q_[k].delay); k++; }
            for (int k = 0; k < nq; k++) q_[k].delay -= run;
            kick.process (kb, run);
            for (int i = 0; i < run; i++) {
                double o[NV]; voices.tick (o); o[KICK] = kb[i]; double l = 0, r = 0, send = 0;
                for (int v = 0; v < NV; v++) {
                    lev[v] += (tl[v] - lev[v]) * sm; snd[v] += (ts[v] - snd[v]) * sm; o[v] *= lev[v];
                    send += o[v] * (sendNow[v] >= 0 ? std::max (snd[v], sendNow[v]) : snd[v]);
                    if (v != KICK) { l += o[v] * panL[v]; r += o[v] * panR[v]; }
                }
                // ---- dust: soft hiss and now and then a tick, only while the music plays
                if (tDust > 0 && playing) { const double w = rng.bi (); dustLp += (w - dustLp) * .25; dustHp += (dustLp - dustHp) * .03; if (rng.uni () < 9.0 / sr) crackle = rng.bi () * rng.uni (); crackle *= .82; const double d = tDust * tDust * ((dustLp - dustHp) * .035 + crackle * .3); l += d; r += d * .7 + tDust * tDust * rng.bi () * .006; }
                double eL, eR, cL, cR; space.tick (send, eL, eR, cL, cR);
                ec += (tEcho - ec) * sm; ch += (tCh - ch) * sm; l += eL * ec + cL * ch; r += eR * ec + cR * ch;
                if (mode) { fL.run (l); fR.run (r); l = mode < 0 ? fL.lp : fL.hp; r = mode < 0 ? fR.lp : fR.hp; }
                // ---- crunch: fewer samples and fewer bits, as an early sampler
                if (crunch > 0) { crPh += crStep; if (crPh >= 1) { crPh -= 1; crL = std::round (l * crBits) / crBits; crR = std::round (r * crBits) / crBits; } l = crL; r = crR; }
                // ---- the kick pushes the rest aside
                duckEnv *= duckFall; const double g = 1 - duckAmt * std::min (1.0, duckEnv); duckNow += (g - duckNow) * duckSm; l *= duckNow; r *= duckNow;
                l += o[KICK]; r += o[KICK];
                if (glue > 0) { l = std::tanh (l * drive) * back; r = std::tanh (r * drive) * back; }
                vol += (tVol - vol) * sm; l *= vol; r *= vol;
                lim = std::max (std::max (std::fabs (l), std::fabs (r)), lim * limRel); if (lim > .944) { const double k = .944 / lim; l *= k; r *= k; }
                L[done + i] = (float)l; R[done + i] = (float)r;
            }
            done += run;
        }
    }
private:
    static double sq (double x) { return x * x; }
    struct Q { int voice; double vel; int delay, variant; double send; bool hand; };
    void push (const Trig& t, bool hand) { if (nq < kQ) q_[nq++] = {t.voice, t.vel, t.delay, t.variant, t.send, hand}; }
    void play (const Q& t) {
        if (t.voice == KICK) {
            const int sw = (int)p[pKick]; const bool heard = t.hand || sw == 0;
            if (heard || sw == 2) duckEnv = .4 + .6 * t.vel;         // Ghost: silent, but the rest still ducks
            if (heard) { kick.noteOff (31, 0); kick.noteOn (31, t.vel, 0); }
            return;
        }
        sendNow[t.voice] = t.send; voices.trigger (t.voice, t.vel, t.variant);
        duckSm = 1 - std::exp (-1 / (.0015 * sr));
    }
    static const int kQ = 128, kRun = 64;
    diep::Engine kick; Voices voices; Space space; Rng rng; Svf fL, fR; Q q_[kQ]; int nq = 0; float kb[kRun];
    double sr = 48000, freePpq = 0, expected = -1e9; long long lastStep = -1; bool wasPlaying = false, smooth = false;
    double lev[NV] = {}, snd[NV] = {}, sendNow[NV], panL[NV], panR[NV], ec = 0, ch = 0, vol = 0, duckEnv = 0, duckNow = 1, duckSm = .015, lim = 0, crL = 0, crR = 0, crPh = 0, dustLp = 0, dustHp = 0, crackle = 0;
};
} // namespace kelder
