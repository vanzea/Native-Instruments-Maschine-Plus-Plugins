// Gerommel - rumble kick engine (header only, no dependencies)
//
// The idea comes from xRumbleVersio by Nicolas Boureau (github.com/nikoleterrible/xRumbleVersio), a firmware for the
// Noise Engineering Versio: repeat the kick on fixed parts of the beat, blur it, drive it, filter it and
// duck it around the kick. This is a new implementation of that signal path; it contains none of his code.
//
//   kick --> soft low-pass --> four taps: 1/16, 1/8, 3/16 and 1 beat later --> reverb --> drive (3 types)
//        --> low cut --> resonant 24 dB low-pass --> ducking --> lows to mono --> soft limit --> + kick --> out
//
// Two parts: Kick makes a kick drum, Rumble makes the rumble out of any kick. Engine puts them together.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace gerommel {
static const double kPi = 3.14159265358979323846;

// ================================================================== parameters
// The id of a parameter is its place in this list. Never change the order once projects have been saved.
enum Id { pPreset, pKick, pRumble, pCutoff, pSpace, pDrive, pFreeze, pVolume,
          pTap2, pTap3, pTap4, pDown, pTiming, pDuck, pDuckTime, pDuckBy,
          pReso, pType, pDecay, pDamp, pAttackCut, pLowCut, pWidth, pMono,
          pPitch, pSweep, pSweepTime, pKickDecay, pPunch, pKickDrive, pSeq, pKeyTrack, kNumParams };
enum Curve { LIN, SQR, LOG, LIST };
struct Def { const char* name; double lo, hi, def; const char* unit; Curve curve; };
static const Def kDefs[kNumParams] = {
    {"Preset", 0, 7, 0, "", LIST}, {"Kick", 0, 100, 80, "%", LIN}, {"Rumble", 0, 100, 80, "%", LIN}, {"Cutoff", 30, 3200, 220, "Hz", LOG},
    {"Space", 0, 100, 0, "%", LIN}, {"Drive", 0, 100, 20, "%", LIN}, {"Freeze", 0, 1, 0, "Off|On", LIST}, {"Volume", -40, 6, -3, "dB", LIN},
    {"16th 2", 0, 100, 0, "%", LIN}, {"Offbeat", 0, 100, 85, "%", LIN}, {"16th 4", 0, 100, 0, "%", LIN}, {"Downbeat", 0, 100, 85, "%", LIN},
    {"Timing", -20, 30, 0, "ms", LIN}, {"Duck", 0, 100, 100, "%", LIN}, {"Duck Time", 5, 75, 24, "%", LIN}, {"Duck By", 0, 1, 0, "Beat|Kick", LIST},
    {"Resonance", 0, 100, 18, "%", LIN}, {"Type", 0, 2, 1, "Pure|Tape|Crunch", LIST}, {"Decay", 0.1, 6, 0.6, "s", LOG}, {"Damping", 100, 4000, 1500, "Hz", LOG},
    {"Soften", 80, 4000, 500, "Hz", LOG}, {"Low Cut", 15, 90, 25, "Hz", LOG}, {"Width", 0, 100, 100, "%", LIN}, {"Mono Below", 40, 300, 90, "Hz", LOG},
    {"Pitch", 30, 90, 48, "Hz", LOG}, {"Sweep", 0, 60, 34, "st", LIN}, {"Sweep Time", 5, 150, 26, "ms", LOG}, {"Kick Decay", 0.06, 1.2, 0.34, "s", LOG},
    {"Punch", 0, 100, 35, "%", LIN}, {"Kick Drive", 0, 100, 25, "%", LIN}, {"Kick Seq", 0, 1, 0, "Off|4 on floor", LIST}, {"Key Track", 0, 1, 0, "Off|On", LIST},
};
inline double toPlain (int id, double n) {
    const Def& d = kDefs[id]; n = std::min (1.0, std::max (0.0, n));
    if (d.curve == LIST) return std::floor (d.lo + (d.hi - d.lo) * n + 0.5);
    if (d.curve == LOG) return d.lo * std::pow (d.hi / d.lo, n);
    if (d.curve == SQR) return d.lo + (d.hi - d.lo) * n * n;
    return d.lo + (d.hi - d.lo) * n;
}
inline double toNorm (int id, double v) {
    const Def& d = kDefs[id]; v = std::min (d.hi, std::max (d.lo, v));
    if (d.curve == LOG) return std::log (v / d.lo) / std::log (d.hi / d.lo);
    const double x = (v - d.lo) / (d.hi - d.lo); return d.curve == SQR ? std::sqrt (x) : x;
}

// ================================================================== small parts
struct OnePole { double a = 1, y = 0; void set (double hz, double sr) { a = 1 - std::exp (-2 * kPi * std::min (hz, sr * 0.45) / sr); } double lp (double x) { return y += a * (x - y); } };

// State-variable filter with trapezoidal integration: stays stable and in tune while the cutoff moves.
struct Svf {
    double g = 0, k = 1, a1 = 1, a2 = 0, a3 = 0, s1 = 0, s2 = 0, bp = 0, lp = 0;
    void set (double hz, double q, double sr) { g = std::tan (kPi * std::min (hz, sr * 0.45) / sr); k = 1 / q; a1 = 1 / (1 + g * (g + k)); a2 = g * a1; a3 = g * a2; }
    double low (double x) { const double v3 = x - s2; bp = a1 * s1 + a2 * v3; lp = s2 + a2 * s1 + a3 * v3; s1 = 2 * bp - s1; s2 = 2 * lp - s2; return lp; }
    double high (double x) { low (x); return x - k * bp - lp; }
    void clear () { s1 = s2 = 0; }
};
struct Line {      // delay line of a fixed length
    std::vector<double> b; int i = 0;
    void size (double ms, double sr) { b.assign ((size_t)std::max (1.0, std::round (ms * 0.001 * sr)), 0.0); i = 0; }
    double read () const { return b[i]; }
    void write (double x) { b[i] = x; if (++i == (int)b.size ()) i = 0; }
    double diffuse (double x, double c) { const double d = read (), v = x - c * d; write (v); return d + c * v; }
};

// ================================================================== the kick
// A sine that drops in pitch, a short burst of noise in front, and soft clipping. A new hit fades the old one
// out in 3 ms, so fast rolls don't click.
struct Kick {
    struct Voice { double ph = 0, t = -1, vel = 0, fade = 1, hz = 48, sweep = 0, tau = .01, dec = .3, punch = 0, n1 = 0; bool dying = false; uint32_t seed = 1; } v[2];
    int cur = 0; double sr = 48000;
    void reset () { v[0] = v[1] = Voice (); }
    void hit (double vel, double hz, const double* p) {
        v[cur].dying = true; cur ^= 1; Voice& x = v[cur]; x = Voice ();
        x.t = 0; x.vel = vel; x.hz = hz; x.sweep = p[pSweep]; x.tau = p[pSweepTime] * 0.001; x.dec = p[pKickDecay]; x.punch = p[pPunch] * 0.01;
    }
    double next (double drive) {
        double s = 0;
        for (Voice& x : v) {
            if (x.t < 0) continue;
            const double env = std::min (1.0, x.t * 2000) * std::exp (-6.9 * std::pow (x.t / x.dec, 1.35) * 0.55);
            const double f = x.hz * std::exp2 (x.sweep / 12 * std::exp (-x.t / x.tau));
            x.ph += f / sr; x.ph -= std::floor (x.ph);
            double y = std::sin (2 * kPi * x.ph) * env;
            if (x.punch > 0 && x.t < 0.03) { x.seed = x.seed * 1664525u + 1013904223u; const double n = (double)(int32_t)x.seed / 2147483648.0; x.n1 += 0.35 * (n - x.n1); y += x.n1 * x.punch * 0.9 * std::exp (-x.t / 0.003); }
            s += y * x.vel * x.fade;
            if (x.dying) { x.fade -= 1 / (0.003 * sr); if (x.fade <= 0) x.t = -1; }
            if (x.t >= 0) { x.t += 1 / sr; if (env < 1e-6 && x.t > 0.01) x.t = -1; }
        }
        const double g = 1 + drive * 5; return std::tanh (s * g) / std::tanh (g) ;
    }
};

// ================================================================== the rumble
struct Rumble {
    double sr = 48000, hzNow = 0, resNow = 0, driveNow = 1, spaceNow = 0, fz = 0, lev[4] = {}, tau = 0, duckG = 1, since = 1e9, fast = 0, slow = 0, quiet = 0, t60 = 0;
    std::vector<float> buf; uint32_t w = 0, mask = 0;
    struct Tap { double cur = -1, next = -1, x = 1; } tap[4];
    Line ap[4], ln[4]; OnePole damp[4], soft; Svf hp[2], f1[2], f2[2], side; double fb[4] = {}; int tick = 0; double typeMix[3] = {0, 1, 0};

    void setSampleRate (double r) {
        sr = r; uint32_t n = 1; while (n < 2.2 * r) n <<= 1;           // one beat at 30 BPM, plus Timing
        buf.assign (n, 0.f); mask = n - 1; w = 0;
        static const double A[4] = {3.7, 5.3, 8.9, 12.1}, L[4] = {31.3, 39.7, 48.1, 58.9};     // milliseconds, no common factors
        for (int i = 0; i < 4; i++) { ap[i].size (A[i], r); ln[i].size (L[i], r); damp[i].y = 0; tap[i] = Tap (); }
        for (int c = 0; c < 2; c++) { hp[c].clear (); f1[c].clear (); f2[c].clear (); } side.clear (); soft.y = 0;
        hzNow = 0; fz = 0; duckG = 1; since = 1e9; fast = slow = 0; quiet = 1e9; tick = 0;
    }
    static double shape (double x, double g, int type) {
        if (type == 0) return std::tanh (x * g) / std::sqrt (0.8 + 0.4 * g);                              // round
        if (type == 1) { const double b = 0.25; return (std::tanh (x * g + b) - std::tanh (b)) * 1.06 / std::sqrt (0.85 + 0.5 * g); }   // lopsided: even overtones too
        const double y = x * g * 1.3; return (y / std::pow (1 + std::pow (std::fabs (y), 5.0), 0.2)) / (0.9 + 0.35 * g) + 0.12 * std::sin (3 * std::max (-1.0, std::min (1.0, y)) * kPi / 2) * std::min (1.0, (g - 1) * 0.6);   // hard corner
    }
    // The beat has started, or a kick was hit: duck.
    void trigger () { since = 0; }

    // x: the kick. phase: place within the beat (0..1). beat: length of a beat in samples. followKick: duck when a
    // kick comes in; heard: a kick starts exactly now (known); listen: find kicks in the signal itself.
    void next (double x, double phase, double beat, bool followKick, bool heard, bool listen, const double* p, double& l, double& r) {
        // --- slow things: every 16 samples
        if ((tick++ & 15) == 0) {
            const double s = hzNow <= 0 ? 1 : 1 - std::exp (-16 / (0.02 * sr));
            if (hzNow <= 0) hzNow = p[pCutoff];
            hzNow *= std::pow (p[pCutoff] / hzNow, s); resNow += s * (p[pReso] * 0.01 - resNow);
            driveNow += s * (1 + std::pow (p[pDrive] * 0.01, 1.3) * 5 - driveNow); spaceNow += s * (p[pSpace] * 0.01 - spaceNow);
            fz += (p[pFreeze] > 0.5 ? 1 - std::exp (-16 / (0.03 * sr)) : 1 - std::exp (-16 / (0.35 * sr))) * ((p[pFreeze] > 0.5) - fz);
            const double q = 0.707 + std::pow (resNow, 1.4) * 5.8;
            for (int c = 0; c < 2; c++) { hp[c].set (p[pLowCut], 0.707, sr); f1[c].set (hzNow, 0.707, sr); f2[c].set (hzNow, q, sr); }
            side.set (p[pMono], 0.707, sr); soft.set (p[pAttackCut], sr);
            for (int i = 0; i < 4; i++) {
                damp[i].set (p[pDamp] * (1 - fz) + 6000 * fz, sr);
                const double g = std::pow (10.0, -3.0 * ln[i].b.size () / sr / p[pDecay]); fb[i] = g + (0.9995 - g) * fz;
            }
            static const int id[4] = {pTap2, pTap3, pTap4, pDown}; static const double part[4] = {.25, .5, .75, 1};
            for (int i = 0; i < 4; i++) {
                const double k = p[id[i]] * 0.01; lev[i] += s * (k * k - lev[i]);
                const double want = std::min ((double)mask - 4, std::max (32.0, beat * part[i] + p[pTiming] * 0.001 * sr));
                if (tap[i].cur < 0) tap[i].cur = want;
                if (tap[i].x >= 1 && std::fabs (want - tap[i].cur) > 0.75) { tap[i].next = want; tap[i].x = 0; }
            }
            for (int i = 0; i < 3; i++) { const double to = (int)p[pType] == i ? 1 : 0; typeMix[i] += std::min (.05, std::max (-.05, to - typeMix[i])); }
        }
        // --- the four repeats; a new position fades in, so the pitch never slides
        buf[w & mask] = (float)soft.lp (x);
        double t[4];
        for (int i = 0; i < 4; i++) {
            t[i] = 0; if (lev[i] < 1e-6) { if (tap[i].x < 1) { tap[i].cur = tap[i].next; tap[i].x = 1; } continue; }
            t[i] = read (tap[i].cur);
            if (tap[i].x < 1) { t[i] += tap[i].x * (read (tap[i].next) - t[i]); tap[i].x += 1 / (0.03 * sr); if (tap[i].x >= 1) tap[i].cur = tap[i].next; }
            t[i] *= lev[i];
        }
        w++;
        double a = t[3] * .707 + t[0] * .85 + t[1] * .15 + t[2] * .6, b = t[3] * .707 + t[0] * .15 + t[1] * .85 + t[2] * .4;
        // --- reverb: four diffusers into four lines that feed each other
        double d = (a + b) * 0.5 * (1 - 0.8 * fz); static const double C[4] = {.7, .7, .65, .6}; for (int i = 0; i < 4; i++) d = ap[i].diffuse (d, C[i]);
        double o[4]; for (int i = 0; i < 4; i++) o[i] = ln[i].read ();
        const double s0 = o[0] + o[1], s1 = o[0] - o[1], s2 = o[2] + o[3], s3 = o[2] - o[3], m[4] = {s0 + s2, s1 + s3, s0 - s2, s1 - s3};
        for (int i = 0; i < 4; i++) ln[i].write (d + damp[i].lp (m[i] * 0.5) * fb[i]);
        const double wet = std::min (1.0, spaceNow + fz * 0.85), dry = 1 - 0.6 * wet;
        a = a * dry + (o[0] + o[2]) * 0.75 * wet; b = b * dry + (o[1] + o[3]) * 0.75 * wet;
        // --- drive, low cut, low-pass
        double c[2] = {a, b};
        for (int k = 0; k < 2; k++) {
            double y = 0; for (int i = 0; i < 3; i++) if (typeMix[i] > 0) y += typeMix[i] * shape (c[k], driveNow, i);
            c[k] = f2[k].low (f1[k].low (hp[k].high (y)));
        }
        // --- ducking: silent, then back up along a curve; on the beat it also dips just before the kick
        if (listen) {
            fast = std::max (std::fabs (x), fast * std::exp (-1 / (0.015 * sr))); quiet += 1;
            if (fast > 2.2 * slow + 0.01 && quiet > 0.12 * sr) { heard = true; quiet = 0; }
            slow += (fast - slow) / (0.08 * sr);
        }
        double at;
        if (followKick) { if (heard) since = 0; at = since / beat; since += 1; } else { at = phase; since = 1e9; }
        const double len = p[pDuckTime] * 0.01, hold = len / 3; double g = at < hold ? 0 : at < len ? (at - hold) / (len - hold) : 1; g *= g;
        if (!followKick && phase > 0.94) { const double q = (1 - phase) / 0.06; g *= q * q; }
        duckG += (1 - p[pDuck] * 0.01 * (1 - 0.7 * fz) * (1 - g) - duckG) / (0.0012 * sr);
        // --- lows to mono, soft limit
        const double mid = (c[0] + c[1]) * 0.5 * duckG, sd = side.high ((c[0] - c[1]) * 0.5) * duckG * p[pWidth] * 0.01;
        l = std::tanh (mid + sd); r = std::tanh (mid - sd);
    }
private:
    double read (double back) const { const double q = std::floor (back), f = back - q; const uint32_t i = w - (uint32_t)q; return buf[i & mask] * (1 - f) + buf[(i - 1) & mask] * f; }
};

// ================================================================== together
struct Engine {
    double p[kNumParams]; Kick kick; Rumble rumble; double sr = 48000, kickG = 0, rumG = 0, vol = 0; bool first = true;
    double outKick = 0, outRumL = 0, outRumR = 0;       // the last sample's parts, for drawing
    Engine () { for (int i = 0; i < kNumParams; i++) p[i] = kDefs[i].def; }
    void setSampleRate (double r) { sr = r; kick.sr = r; kick.reset (); rumble.setSampleRate (r); first = true; }
    static double soft (double x) { const double a = std::fabs (x); return a <= 0.8 ? x : std::copysign (0.8 + 0.2 * std::tanh ((a - 0.8) / 0.2), x); }
    // One sample. inL/inR: a kick from outside (0 when the built-in one plays); hit: velocity of a new built-in kick, or 0.
    void next (double inL, double inR, double hit, int note, double phase, double beat, bool followKick, bool heard, bool listen, double& l, double& r) {
        if (hit > 0) { kick.hit (hit, p[pPitch] * (p[pKeyTrack] > 0.5 ? std::exp2 ((note - 60) / 12.0) : 1), p); heard = true; }
        const double k = kick.next (p[pKickDrive] * 0.01), s = first ? 1 : 1 / (0.01 * sr); first = false;
        double a, b; rumble.next (k + (inL + inR) * 0.5, phase, beat, followKick, heard, listen, p, a, b);
        kickG += s * (p[pKick] * 0.01 - kickG); rumG += s * (std::pow (p[pRumble] * 0.01, 1.5) - rumG); vol += s * ((p[pVolume] <= -39.9 ? 0 : std::pow (10.0, p[pVolume] / 20)) - vol);
        outKick = (k + (inL + inR) * 0.5) * kickG * vol; outRumL = a * rumG * vol; outRumR = b * rumG * vol;
        l = soft (((k + inL) * kickG + a * rumG) * vol); r = soft (((k + inR) * kickG + b * rumG) * vol);
    }
};

// ================================================================== presets
// What differs from the defaults. A preset leaves Volume, Freeze, Duck By, Kick Seq and Key Track alone.
struct Change { int id; double v; }; struct Preset { const char* name; Change c[22]; };
static const int kNumPresets = 8;
static const Preset kPresets[kNumPresets] = {
    {"Offbeat", {{-1, 0}}},
    {"Rolling 16ths", {{pTap2, 80}, {pTap3, 88}, {pTap4, 92}, {pDown, 55}, {pCutoff, 170}, {pSpace, 12}, {pDrive, 35}, {pDuckTime, 22}, {pKickDecay, .22}, {-1, 0}}},
    {"Warehouse", {{pTap2, 45}, {pTap3, 75}, {pTap4, 60}, {pDown, 65}, {pCutoff, 300}, {pSpace, 70}, {pDecay, 1.8}, {pDamp, 900}, {pDrive, 45}, {pReso, 25}, {pDuckTime, 40}, {pRumble, 84}, {-1, 0}}},
    {"Deep sub", {{pTap3, 90}, {pTap4, 70}, {pDown, 70}, {pCutoff, 85}, {pReso, 30}, {pType, 0}, {pDrive, 30}, {pSpace, 25}, {pDecay, .9}, {pPitch, 43}, {pKickDecay, .42}, {pRumble, 82}, {-1, 0}}},
    {"Laid back", {{pTap2, 30}, {pTap3, 90}, {pTap4, 65}, {pDown, 60}, {pTiming, 18}, {pCutoff, 240}, {pSpace, 30}, {pDrive, 30}, {pDuckTime, 34}, {-1, 0}}},
    {"Crunch", {{pTap2, 70}, {pTap3, 85}, {pTap4, 80}, {pDown, 60}, {pCutoff, 750}, {pReso, 20}, {pType, 2}, {pDrive, 75}, {pSpace, 20}, {pAttackCut, 900}, {pKickDrive, 60}, {pPitch, 51}, {pRumble, 66}, {-1, 0}}},
    {"Acid throat", {{pTap2, 75}, {pTap3, 80}, {pTap4, 85}, {pDown, 40}, {pCutoff, 420}, {pReso, 78}, {pDrive, 70}, {pSpace, 15}, {pAttackCut, 1500}, {pRumble, 64}, {-1, 0}}},
    {"Endless cloud", {{pTap2, 50}, {pTap3, 70}, {pTap4, 70}, {pDown, 70}, {pCutoff, 190}, {pSpace, 100}, {pDecay, 5}, {pDamp, 600}, {pDrive, 40}, {pDuckTime, 65}, {pRumble, 86}, {-1, 0}}},
};
inline bool inPreset (int i) { return i != pPreset && i != pVolume && i != pFreeze && i != pDuckBy && i != pSeq && i != pKeyTrack; }
inline void presetValues (int n, double* v) { for (int i = 0; i < kNumParams; i++) v[i] = kDefs[i].def; v[pPreset] = n; for (const Change* c = kPresets[n].c; c->id >= 0; c++) v[c->id] = c->v; }
} // namespace gerommel
