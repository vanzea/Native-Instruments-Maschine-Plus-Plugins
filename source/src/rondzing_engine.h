// Rondzing - physical-modelling feedback synthesizer engine (header only, no dependencies)
//
// A port of the browser page "Rondzing feedback synth" (source/ref/). The page calls itself an
// independent rebuild of the sound engine of ACOPLE Lite by Lihuel Sosa, not affiliated with it.
// The arithmetic follows the page line by line in double precision, so the same settings and notes
// give the same sound (tools/rondzing_reference.js and test_rondzing.cpp compare the two).
//
// SIGNAL PATH
//
//   up to 8 voices, each:
//     exciter (Strike, Scrape, Bow or Burst) --> 8 tuned partials (a wooden bar or a steel spring)
//          ^                                          |
//          +---- Bow and Rub feel how the bar moves --+
//   all voices --> spring tank (two delay loops that feed back into each other)
//              --> contact microphone colour and saturation --> chamber (reverb) --> filter --> out
//
// ADDED FOR THE MASCHINE+ (at their defaults they change nothing)
//   Rub, Grip   the page rubs the body when you drag over its picture; here a knob does it
//   Linger      on the page a Scrape goes on after the note until Kill. Linger off lets it stop
//   stopLinger  called when the host stops playing, so a scrape does not go on for ever
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rondzing {
static const double PI = 3.14159265358979323846, TAU = 2 * PI;
inline double clampd (double x, double a, double b) { return x < a ? a : x > b ? b : x; }
inline double tidy (double x) { return (x > -1e-20 && x < 1e-20) || x != x ? 0 : x; }    // no denormals, no NaN
inline double safe (double x) { return x != x ? 0 : tidy (clampd (x, -16, 16)); }
inline double pole (double tau, double sr) { return std::exp (-1 / (tau * sr)); }

// ================================================================== parameters
// key = the name on the page, label = the name on the Maschine display. Skew bends the knob:
// value = min + (max - min) * position^(1/skew), rounded to the page's step.
enum Id { mode, force, decay, tone, node, body, pitch, stiff, ring, drop, mix, tension, feedback, organic, contact, grit,
          chamber, size, filter, output, mono, track, kNumParams };
enum Show { LIST, PERCENT, SECONDS, SEMI, DB, FILT };
struct Def { const char* key; const char* label; double lo, hi, def, step, skew; Show show; const char* items; };
static const Def kDefs[kNumParams] = {
    {"mode", "Exciter", 0, 3, 0, 1, 1, LIST, "Strike|Scrape|Bow|Burst"}, {"force", "Force", 0, 1, .8, .001, 1, PERCENT, ""},
    {"decay", "Decay", .004, 2, .05, .0005, .35, SECONDS, ""}, {"tone", "Tone", 0, 1, .45, .001, 1, PERCENT, ""},
    {"node", "Node", .02, .98, .4, .001, 1, PERCENT, ""}, {"body", "Body", 0, 1, 0, 1, 1, LIST, "Wood|Spring"},
    {"pitch", "Pitch", -24, 24, 0, .1, 1, SEMI, ""}, {"stiff", "Stiffness", 0, 1, .2, .001, 1, PERCENT, ""},
    {"ring", "Ring", .04, 6, .8, .001, .38, SECONDS, ""}, {"drop", "Pitch Drop", 0, 24, 4, .1, 1, SEMI, ""},
    {"mix", "Tank Mix", 0, 1, .3, .001, 1, PERCENT, ""}, {"tension", "Tension", 0, 1, .4, .001, 1, PERCENT, ""},
    {"feedback", "Feedback", 0, .97, .3, .001, 1, PERCENT, ""}, {"organic", "Organic", 0, 1, .2, .001, 1, PERCENT, ""},
    {"contact", "Contact", 0, 1, .45, .001, 1, PERCENT, ""}, {"grit", "Grit", 0, 1, .3, .001, 1, PERCENT, ""},
    {"chamber", "Chamber", 0, 1, .2, .001, 1, PERCENT, ""}, {"size", "Size", 0, 1, .5, .001, 1, PERCENT, ""},
    {"filter", "Filter", -1, 1, 0, .001, 1, FILT, ""}, {"output", "Output", -24, 12, 0, .1, 1, DB, ""},
    {"mono", "Voices", 0, 1, 0, 1, 1, LIST, "Poly|Mono"}, {"track", "Key Track", 0, 1, 1, 1, 1, LIST, "Fixed|Track"},
};
inline double toPlain (int id, double x) {
    const Def& d = kDefs[id]; x = clampd (x, 0, 1);
    if (d.show == LIST) return std::floor (x * d.hi + .5);
    return clampd (d.lo + std::floor ((d.hi - d.lo) * std::pow (x, 1 / d.skew) / d.step + .5) * d.step, d.lo, d.hi);
}
inline double toNorm (int id, double v) { const Def& d = kDefs[id]; return std::pow (clampd ((v - d.lo) / (d.hi - d.lo), 0, 1), d.skew); }

// The page's eight presets: values in the order of Id.
struct Preset { const char* name; double v[kNumParams]; };
static const int kNumPresets = 8;
static const Preset kPresets[kNumPresets] = {
    //                 mode force decay tone node body pitch stiff ring drop mix tens feedb org cont grit cham size filt out mono track
    {"Floor knock",    {0, .9,  .04, .24, .46, 0, -9,  .1,  .45, 14, .08, .35, .12, .12, .28, .42, .1,  .35, 0, 1,  1, 1}},
    {"Hollow log",     {0, .76, .03, .5,  .3,  0, 5,   .24, .7,  3,  .22, .5,  .25, .35, .52, .18, .3,  .4,  0, 2,  0, 1}},
    {"Stairwell",      {0, .95, .09, .2,  .5,  0, -16, .06, 2.4, 19, .25, .18, .4,  .15, .3,  .5,  .6,  .85, 0, 0,  0, 1}},
    {"Slinky",         {0, .8,  .03, .72, .2,  1, 0,   .7,  1.6, 6,  .85, .28, .72, .3,  .6,  .35, .2,  .5,  0, 0,  0, 1}},
    {"Dry hinge",      {1, .7,  .35, .76, .14, 1, 7,   .5,  .6,  0,  .5,  .7,  .4,  .5,  .75, .3,  .2,  .35, 0, 2,  0, 1}},
    {"Night shift",    {2, .7,  1.2, .42, .33, 1, -7,  .3,  3.4, 0,  .48, .36, .58, .25, .5,  .3,  .62, .75, 0, -1, 0, 1}},
    {"Runaway tank",   {3, .9,  .5,  .6,  .26, 1, -5,  .6,  1.8, 3,  .82, .6,  .93, .3,  .72, .6,  .35, .6,  0, -4, 1, 1}},
    {"Fuse bass",      {0, .86, .03, .55, .42, 0, -12, .04, .65, 4,  .12, .48, .2,  .08, .66, .72, .06, .3,  0, 0,  1, 1}},
};

// ================================================================== building blocks
// Random numbers (xorshift32), the same sequence as on the page.
struct Noise {
    uint32_t s; explicit Noise (uint32_t seed = 1) : s (seed) {}
    double next () { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s >> 8) / 16777216.0; }     // 0..1
    double bi () { return next () * 2 - 1; }                                                     // -1..1
};
// State-variable filter: low-, band- and high-pass at once.
struct SVF {
    double sr = 48000, f = -1, q = -1, s1 = 0, s2 = 0, lp = 0, bp = 0, hp = 0, k = 1, a = 1, b = 0, c = 0;
    void clear () { s1 = s2 = lp = bp = hp = 0; }
    void tune (double hz, double Q) {
        if (hz == f && Q == q) return;
        f = hz; q = Q; const double g = std::tan (PI * clampd (hz, 18, sr * .45) / sr);
        k = 1 / clampd (Q, .35, 18); a = 1 / (1 + g * (g + k)); b = g * a; c = g * b;
    }
    void run (double x) {
        const double d = x - s2, B = a * s1 + b * d, L = s2 + b * s1 + c * d;
        s1 = tidy (2 * B - s1); s2 = tidy (2 * L - s2); bp = B; lp = L; hp = x - k * B - L;
    }
};
// Smooths a knob so that turning it does not click.
struct Glide { double c = 1, v = 0; void init (double tau, double sr, double start = 0) { c = 1 - pole (tau, sr); v = start; } double to (double t) { return v = tidy (v + (t - v) * c); } };
// Takes out the constant part of a signal.
struct DCBlock { double r = 0, x = 0, y = 0; void init (double hz, double sr) { r = std::exp (-TAU * hz / sr); clear (); } void clear () { x = y = 0; } double run (double in) { const double o = tidy (y * r + in - x); x = in; return y = o; } };

// The two bodies: how the eight partials are tuned (ratio), how loud they are (weight), and how much
// faster the high ones die (damp).
struct Body { double ratio[8], weight[8], damp; };
static const Body kBodies[2] = {
    {{1, 1.58, 2.13, 2.76, 3.41, 4.19, 5.12, 6.28}, {1, .72, .56, .42, .30, .22, .16, .11}, 1.15},      // wood
    {{1, 1.41, 2.03, 2.89, 3.67, 4.71, 5.93, 7.42}, {.78, .88, .76, .64, .52, .41, .31, .22}, .52}};    // spring
enum Mode { STRIKE, SCRAPE, BOW, BURST };

// ================================================================== one voice
struct Voice {
    double sr = 48000; Noise rng; SVF main, rub, snap; Glide speed; double dropPole = 0;
    double re[8] = {}, im[8] = {}, cr[8] = {}, ci[8] = {}, gain[8] = {};        // the partials: rotating, shrinking vectors
    long long age = 0; bool on = false, gate = false, held = false, wait = false, touch = false; int note = -1, burstLeft = 0;
    double env = 0, click = 0, bow = 0, phase = 0, tick = 0, last = 0, speedTo = 0, grip = .5, vel = 0, hz = 130.8, toneOff = 0, nodeOff = 0, detune = 1, dropEnv = 1, pan = 0;
    double e = 0, t = 0, decayPole = 0, bodyPole = 0, clickPole = 0, attack = 0, fall = 0;
    double floor = .35; bool sink = false, sleepy = false, asleep = false;   // the part of a scrape that never stops, and whether it now may
    double seen[5] = {-1, -1, -1, -1, -1};          // what the partials were last computed for

    void init (int i, double rate) {
        sr = rate; rng = Noise (0x13579bdfu + (uint32_t)i * 7919u); main.sr = rub.sr = snap.sr = rate; speed.init (.018, rate); dropPole = pole (.026, rate); age = 0; clear ();
    }
    void clear () {
        on = gate = held = wait = touch = false; env = click = bow = phase = tick = last = speedTo = 0; speed.v = 0; burstLeft = 0; grip = .5; vel = 0; hz = 130.8; toneOff = nodeOff = 0;
        detune = 1; dropEnv = 1; pan = 0; note = -1; main.clear (); rub.clear (); snap.clear (); for (int n = 0; n < 8; n++) re[n] = im[n] = 0;
        floor = .35; sink = asleep = false; seen[0] = -1;
    }
    void release () { gate = touch = held = wait = false; speedTo = 0; }

    // Values that need refreshing only every few samples: filter tunings, envelope speeds, partials.
    void control (const double* p, double bend, double wheel) {
        e = clampd (wheel * .25 + p[force], .05, 1.25); t = clampd (toneOff + p[tone], .02, .98);
        const double len = p[decay]; decayPole = std::exp (-6.9 / std::max (1.0, len * sr));
        switch ((int)p[mode]) {
            case STRIKE:
                main.tune (115 * std::pow (100.0, t), t * 1.45 + .78); snap.tune (t * 4200 + 1400, t * 1.2 + 1.1);
                bodyPole = std::exp (-6.9 / std::max (1.0, sr * (len * .35 + .006))); clickPole = std::exp (-6.9 / std::max (1.0, sr * (len * .06 + .012))); break;
            case SCRAPE: main.tune (450 * std::pow (18.0, t), e * 2.5 + 1.8); attack = pole (.008, sr); break;
            case BOW: main.tune (500 * std::pow (24.0, t), t * 1.2 + .85); attack = pole ((1 - .7 * e) * .25 + .015, sr); fall = pole (std::max (.03, len * .85), sr); break;
            default: main.tune (220 * std::pow (2.0, 5 * t), e * 2.2 + .85); rub.tune (clampd (hz * 2, 120, 3500), 1.4);
        }
        const double st = p[stiff], f0 = clampd (hz * detune * bend * std::pow (2.0, (p[pitch] + p[drop] * dropEnv) / 12), 20, sr * .36), at = clampd (p[node] + nodeOff, .04, .96);
        // The partials take the most work, so they are left alone while nothing they depend on moves.
        if (seen[0] == f0 && seen[1] == at && seen[2] == st && seen[3] == p[ring] && seen[4] == p[body]) return;
        seen[0] = f0; seen[1] = at; seen[2] = st; seen[3] = p[ring]; seen[4] = p[body];
        const Body& B = kBodies[(int)p[body]]; const double s1 = std::sin (PI * at), damp = B.damp * (1 - .45 * st), bendy = st * st * .58, lo = sr * .35, hi = sr * .43;
        for (int n = 0; n < 8; n++) {
            const double f = f0 * B.ratio[n] * std::sqrt (1 + bendy * n * n);          // stiffness stretches the high partials
            if (f >= hi) { gain[n] = -1; continue; }                                   // too high for the sample rate
            const double fade = f > lo ? (hi - f) / (hi - lo) : 1, over = std::max (1.0, f / std::max (20.0, f0)) - 1;
            const double t60 = std::max (.012, p[ring] / (1 + damp * std::pow (over, .72)));
            const double r = clampd (std::exp (-6.90775 / (t60 * sr)), .5, .9999), w = TAU * f / sr;
            cr[n] = r * std::cos (w); ci[n] = r * std::sin (w);
            const double reach = std::fabs (std::sin ((n + 1) * PI * at)) * .9 + .1;   // a partial with a knot at Node is hardly set off
            const double shape = n ? (n * .28 * (1 - s1) + 1) * (1 + .55 * st) : (s1 * .95 + .45) * (1 - .14 * st);
            gain[n] = B.weight[n] * reach * shape * fade * (std::sqrt (std::max (0.0, 1 - r * r)) * .55 + .14);
        }
    }

    // Stick and slip: something is rubbed over the body.
    double friction (double sp) {
        double tooth = 0; tick += ((t + .5) * std::min (sp, 1.2) * 220 + 24) / sr;
        if (tick >= 1) { tick -= 1; tooth = (rng.next () * .8 + .6) * (grip * .55 + .45); }
        const double push = std::min (sp, 1.0), v = (grip * .55 + .25) * push - .65 * clampd (last, -2.5, 2.5);
        const double slip = v * std::exp (-2.6 * v * v) * 1.9, hiss = rng.bi () * .22, m = clampd ((sp - .18) * 1.4, 0, 1);
        rub.tune (380 * std::pow (18.0, std::max (.05, t * .7 + grip * .3)), grip * 1.4 + 1.2);
        rub.run ((tooth * 2.1 + push * hiss) * (m * .85 + .35) + slip * (1 - .55 * m));
        return e * rub.bp * 1.35;
    }

    // What sets the body in motion.
    double excite (const double* p, double wheel) {
        const double sp = tidy (speed.to (speedTo)), rubbed = touch && sp > .015 ? friction (sp) : 0;
        switch ((int)p[mode]) {
            case STRIKE: {      // a 1.2 ms burst, a noise tail and a low thump
                double hit = 0; if (burstLeft > 0) { burstLeft--; hit = (rng.bi () * .4 + .6) * (e * .85 + .45); }
                const double n = rng.bi () * env, c = click; main.run (hit * 1.45 + n * 1.25); snap.run (hit * 1.35 + n * .85);
                phase += TAU * clampd ((c * 1.5 + 1.25) * hz, 42, 340) / sr; if (phase > TAU) phase -= TAU;
                env *= bodyPole; click *= clickPole;
                return (main.lp + snap.hp * t * t * 1.15 + std::sin (phase) * c * (1 - .88 * t) * 1.35) * e + rubbed;
            }
            case SCRAPE: {      // irregular teeth and noise
                double tooth = 0; tick += (wheel * .6 + 1) * (vel * .7 + .65) * (t * 190 + 18) * (touch ? sp * 1.45 + .45 : 1) / sr;
                if (tick >= 1) { tick -= 1; const double a = rng.next (); tooth = (rng.bi () * .65 + .65) * (a * .9 + .55); }
                main.run (tooth * 2.4 + rng.bi () * .32);
                const double goal = gate ? (touch ? std::min (sp, 1.0) * .65 + .35 : .55) : 0;
                env += (goal - env) * (1 - (gate ? attack : decayPole));
                if (burstLeft > 0) { burstLeft--; env = std::max (env, .9); }
                if (sink && !gate) floor = tidy (floor * decayPole);
                return e * main.bp * (env + floor) * 1.35 + rubbed * .5;
            }
            case BOW: {         // friction between a steady bow and the moving body
                bow += ((gate ? 1 : 0) - bow) * (1 - (gate ? attack : fall)); env = bow;
                const double v = (e * .62 + .18) * vel * (touch ? grip * .75 + .55 : 1) - .72 * clampd (last, -2.5, 2.5);
                const double n = rng.bi () * (e * .14 + .08), slip = v * std::exp (-2.8 * v * v) * 2.15;
                phase += TAU * hz / sr; if (phase > TAU) phase -= TAU;
                main.run (std::sin (phase) * .14 + slip + n);
                return rubbed * .45 + (e * .55 + .65) * bow * main.lp;
            }
            default: {          // a burst of crackling noise
                const double n = rng.bi (), c = rng.bi (), x = n + (rng.next () > .94 - .08 * e ? c * 2.2 : 0);
                main.run (x); rub.run (n); env *= decayPole;
                return e * (rub.bp * .6 + (t * .75 + .55) * main.hp) * env * 1.45 + rubbed;
            }
        }
    }

    double run (const double* p, double wheel) {
        const double x = safe ((vel * .65 + .35) * excite (p, wheel));
        env = tidy (env); click = tidy (click); bow = tidy (bow); dropEnv = tidy (dropEnv * dropPole);
        double sum = 0;
        for (int n = 0; n < 8; n++) {
            if (gain[n] < 0) { re[n] *= .92; im[n] *= .92; continue; }
            const double a = re[n], b = im[n], q = a * ci[n] + b * cr[n];
            re[n] = tidy (a * cr[n] - b * ci[n] + x * gain[n]); im[n] = tidy (q); sum += n & 1 ? -.88 * q : q;
        }
        last = tidy (std::tanh (sum * .74) * 1.15);
        if (!gate && env <= 1e-4 && click <= 1e-4 && bow <= 1e-4 && speed.v <= 1e-3) {       // silent: the voice is free
            double en = 0; for (int n = 0; n < 8; n++) en += re[n] * re[n] + im[n] * im[n];
            if (en < 1e-9) on = false;
        }
        // On the page a bowed or burst voice never counts as free, because its click value never falls. It
        // is silent all the same, so here it stops computing until its next note (only saves work).
        if (sleepy && (int)p[mode] != STRIKE && !gate && env <= 1e-4 && bow <= 1e-4 && speed.v <= 1e-3 && ((int)p[mode] != SCRAPE || floor < 1e-5)) {
            double en = 0; for (int n = 0; n < 8; n++) en += re[n] * re[n] + im[n] * im[n];
            if (en < 1e-9) asleep = true;
        }
        const int m = (int)p[mode]; return last + x * (m == STRIKE || m == BURST ? .14 : .05);
    }
};

// ================================================================== effects
// Spring tank: two delay loops. Four all-pass filters smear every echo, high tones later than low
// ones, which gives the "boing". The loops feed themselves and each other.
struct SpringTank {
    double sr = 48000; std::vector<float> L, R; int w = 0; Glide mix, ten, fb; double sL[4] = {}, sR[4] = {}, lpL = 0, lpR = 0, ph = 0, d = -1, dd = 0, g = 0, lc = 0, dry = 1, wet = 0; DCBlock dcL, dcR;
    void init (double rate) { sr = rate; L.assign (16384, 0.f); R.assign (16384, 0.f); w = 0; mix.init (.018, sr); ten.init (.025, sr); fb.init (.018, sr); dcL.init (22, sr); dcR.init (22, sr); ph = 0; d = -1; clear (); }
    void clear () { std::fill (L.begin (), L.end (), 0.f); std::fill (R.begin (), R.end (), 0.f); for (int i = 0; i < 4; i++) sL[i] = sR[i] = 0; lpL = lpR = 0; dcL.clear (); dcR.clear (); }
    void control (int K) {
        const double T = ten.v, m = mix.v; g = T * .24 + .48; lc = clampd (1 - std::exp (-TAU * (2200 + 5600 * T) / sr), .05, .92);
        const double to = 34 * std::pow (3.8 / 34, T) * sr * .001;       // a tight spring is a short one: 34 ms down to 3.8 ms
        if (d < 0) d = to;
        dd = (to - d) / K; dry = std::cos (m * PI * .42); wet = std::sin (m * PI * .5) * 1.15;
    }
    double tap (const std::vector<float>& b, double del) const { const double p = w - clampd (del, 8, 16376), fl = std::floor (p); const int i = (int)fl; const double a = b[i & 16383]; return a + (b[(i + 1) & 16383] - a) * (p - fl); }
    double disperse (double x, double* s) const { for (int i = 0; i < 4; i++) { const double y = s[i] - g * x; s[i] = tidy (x + g * y); x = y; } return x; }
    void run (double& l0, double& r0) {
        const double f = fb.v; d += dd; if (mix.v < 1e-4 && f < 1e-4) return;
        ph += TAU * .65 / sr; if (ph > TAU) ph -= TAU;
        const double wob = std::sin (ph) * .00035 * sr, l = disperse (tap (L, d + wob), sL), r = disperse (tap (R, d * 1.073 - wob), sR);
        lpL = tidy (lpL + (l - lpL) * lc); lpR = tidy (lpR + (r - lpR) * lc);
        const double push = 1 + .65 * f, G = f * .965;
        const double a = dcL.run (std::tanh (clampd ((lpL * .86 + lpR * .14) * push, -9, 9))), b = dcR.run (std::tanh (clampd ((lpR * .86 + lpL * .14) * push, -9, 9)));
        L[w] = (float)safe (l0 * .72 + G * a); R[w] = (float)safe (r0 * .72 + G * b); w = (w + 1) & 16383;
        l0 = safe (l0 * dry + a * wet); r0 = safe (r0 * dry + b * wet);
    }
};
// Contact: the thin, honky colour of a contact microphone, then saturation (Grit) at twice the
// sample rate to keep the added overtones clean.
struct Contact {
    SVF hp, bp, aa; DCBlock dc; double prev = 0, c = 0, g = 0, drive = 1, bias = 0, off = 0, fold = 0, trim = 1;
    void init (double sr) { hp.sr = bp.sr = sr; aa.sr = sr * 2; aa.tune (sr * .42, .707); dc.init (15, sr); clear (); }
    void clear () { hp.clear (); bp.clear (); aa.clear (); dc.clear (); prev = 0; }
    void control (double C, double G) { c = C; g = G; hp.tune (240 * c * c + 22, .707); bp.tune (950 * std::pow (5.15, c), c * 3.2 + 1.6); drive = 1 + 18 * g * g; bias = .16 * g; off = std::tanh (bias * drive); fold = .3 * g * g; trim = 1 / (1 + .92 * g); }
    double bend (double x) const { return (std::tanh (clampd ((x + bias) * drive, -9, 9)) - off) * (1 - fold) + std::sin (clampd (drive * x * .85, -PI, PI)) * fold; }
    double run (double x) {
        const double k = c * .88;
        if (c > .001) { hp.run (x); bp.run (hp.hp); x = x * (1 - k) + (hp.hp * .85 + bp.bp * (c * 1.65 + .75)) * k; }
        const double mid = (prev + x) * .5; prev = x;
        if (g > .001) { aa.run (bend (mid)); aa.run (bend (x)); x = dc.run (aa.lp * trim); }
        return safe (x);
    }
};
// Chamber: two diffusers per side into four delay lines that feed each other.
struct Chamber {
    double sr = 48000; Glide amt, size; std::vector<float> W[4], ap[4]; int w = 0, aw = 0, d1 = 4, d2 = 4; double lp[4] = {}, ph = 0, sc = -1, ds = 0, lc = 0, loop = 0, dry = 1, wet = 0; DCBlock dcL, dcR;
    void init (double rate) { sr = rate; amt.init (.018, sr); size.init (.035, sr); for (auto& b : W) b.assign (32768, 0.f); for (auto& b : ap) b.assign (4096, 0.f); w = aw = 0; d1 = (int)clampd (std::trunc (sr * .0047), 4, 4092); d2 = (int)clampd (std::trunc (sr * .0113), 4, 4092); dcL.init (28, sr); dcR.init (28, sr); ph = 0; sc = -1; clear (); }
    void clear () { for (auto& b : W) std::fill (b.begin (), b.end (), 0.f); for (auto& b : ap) std::fill (b.begin (), b.end (), 0.f); for (double& x : lp) x = 0; dcL.clear (); dcR.clear (); }
    void control (int K) {
        const double s = size.v, a = amt.v; lc = clampd (1 - std::exp (-TAU * (1800 + 5400 * (1 - .65 * s)) / sr), .04, .92);
        loop = (std::pow (s, .72) * .485 + .46) * .5; const double to = s * .8 + .45; if (sc < 0) sc = to;
        ds = (to - sc) / K; dry = std::cos (a * PI * .5 * .88); wet = std::sin (a * PI * .5) * 1.28;
    }
    double diffuse (double x, std::vector<float>& b, int d) { const double o = b[(aw - d) & 4095], v = safe (x - .58 * o); b[aw] = (float)v; return (x - .58 * o) * .58 + o; }
    double read (int i, double d) { const double p = w - clampd (d, 16, 32752), fl = std::floor (p); const int k = (int)fl; const double a = W[i][k & 32767]; return lp[i] = tidy (lp[i] + (a + (W[i][(k + 1) & 32767] - a) * (p - fl) - lp[i]) * lc); }
    void run (double& l0, double& r0) {
        sc += ds; if (amt.v < 1e-4) return;
        const double ms = sc * sr * .001; double l = diffuse (l0, ap[0], d1); l = diffuse (l, ap[1], d2); double r = diffuse (r0, ap[2], d1); r = diffuse (r, ap[3], d2);
        aw = (aw + 1) & 4095; ph += TAU * .37 / sr; if (ph > TAU) ph -= TAU;
        const double m = (size.v * .00045 + .00065) * std::sin (ph) * sr;
        const double a = read (0, 37.3 * ms + m), b = read (1, 53.9 * ms - m), c = read (2, 71.7 * ms + .72 * m), d = read (3, 97.1 * ms - .72 * m), g = loop, mid = (l + r) * .375;
        W[0][w] = (float)safe ((a + b + c + d) * g + l * .8); W[1][w] = (float)safe ((a - b + c - d) * g + r * .8);
        W[2][w] = (float)safe ((a + b - c - d) * g + mid); W[3][w] = (float)safe ((a - b - c + d) * g - mid); w = (w + 1) & 32767;
        const double x = dcL.run ((a + c - .55 * b + .35 * d) * .85), y = dcR.run ((b + d + .55 * c - .35 * a) * .85);
        l0 = safe (l0 * dry + x * wet); r0 = safe (r0 * dry + y * wet);
    }
};
// Rounds off peaks above 0.78, so the output never passes 0.95.
inline double soft (double x) { const double a = std::fabs (x); return a <= .78 ? x : (x < 0 ? -1 : 1) * (.78 + .164 * std::tanh ((a - .78) / .164)); }

// ================================================================== the instrument
class Engine {
public:
    double p[kNumParams];                       // plain values of the page's parameters
    double bend = 0, wheel = 0;                 // pitch bend in semitones, modulation wheel 0..1
    double rubSpeed = 0, rubGrip = .5;          // added: rub every held note at this speed (0..1) and pressure
    bool sleep = true;                          // silent voices stop computing; off only for the comparison with the page
    bool linger = true;                         // added: a scrape goes on after its note, as on the page

    Engine () { std::copy (kPresets[0].v, kPresets[0].v + kNumParams, p); setSampleRate (48000); }
    void setSampleRate (double s) { sr = std::max (8000.0, s); reset (); }
    void reset () {
        n = 0; rng = Noise (0x9e3779b9u); for (int i = 0; i < 8; i++) v[i].init (i, sr);
        tank.init (sr); cL.init (sr); cR.init (sr); room.init (sr); color.init (.015, sr); gritG.init (.015, sr); filt.init (.014, sr); gainG.init (.012, sr, 1);
        fL = SVF (); fR = SVF (); fL.sr = fR.sr = sr; oL.init (10, sr); oR.init (10, sr); pedal = false; count = 0; killing = 0; killLen = std::max (32, (int)(sr * .005)); nq = 0; rubbing = false;
    }
    // Events; at = position in the next block.
    void noteOn (int note, double vel, int at) { push ({0, note, vel, at}); }
    void noteOff (int note, int at) { push ({1, note, 0, at}); }
    void setPedal (bool down) { if (down == pedal) return; pedal = down; if (!down) for (Voice& x : v) if (x.wait) x.release (); }
    void kill () { killing = killLen; }          // fade everything out in 5 ms and empty all echoes
    void stopLinger () { for (Voice& x : v) x.sink = true; }
    int active () const { int k = 0; for (const Voice& x : v) k += x.on && !x.asleep; return k; }

    void process (float* L, float* R, int count_) {
        int pos = 0;
        while (pos < count_) {      // cut the block at every note
            int next = count_, which = -1; for (int k = 0; k < nq; k++) if (q[k].at < next) { next = q[k].at; which = k; }
            next = std::max (next, pos); if (next > pos) { render (L + pos, R + pos, next - pos); pos = next; }
            if (which >= 0) { const Ev e = q[which]; for (int k = which; k + 1 < nq; k++) q[k] = q[k + 1]; nq--; if (e.type == 0 && e.vel > 0) start (e.note, e.vel); else stop (e.note); }
        }
        for (int k = 0; k < nq; k++) q[k].at -= count_;
    }

private:
    struct Ev { int type, note; double vel; int at; };
    void push (Ev e) { e.at = std::max (e.at, 0); if (nq < 64) q[nq++] = e; }
    double bendRatio () const { return std::pow (2.0, bend / 12); }

    // Which voice plays a new note: a free one, else the oldest whose key is up, else the oldest.
    int pick () const {
        if (p[mono] > .5) return 0;
        for (int i = 0; i < 8; i++) if (!v[i].on) return i;
        int b = -1; for (int i = 0; i < 8; i++) if (!v[i].held && (b < 0 || v[i].age < v[b].age)) b = i;
        if (b < 0) for (int i = 0; i < 8; i++) if (b < 0 || v[i].age < v[b].age) b = i;
        return b;
    }
    void start (int note, double vel) {
        const int i = pick (); Voice& x = v[i]; const double org = p[organic]; const bool tr = p[track] > .5;
        const double hz = tr ? 440 * std::pow (2.0, (note - 69) / 12.0) : 130.813;
        if (!tr) rng.next ();
        rng.next (); const double a = rng.bi (), b = rng.bi (), c = rng.bi (), d = rng.bi ();      // Organic: every hit a little different
        x.on = x.held = x.gate = true; x.wait = false; x.touch = false; x.note = note; x.age = ++count;
        x.vel = clampd (vel * (1 + .15 * org * d), .08, 1); x.hz = clampd (hz, 24, 3500);
        x.toneOff = clampd ((tr ? 0 : clampd ((note - 48) / 48.0, -.35, .35)) + org * .18 * c, -.35, .35);
        x.detune = clampd (std::pow (2.0, 45 * org * a / 1200), .96, 1.04); x.nodeOff = clampd (.22 * org * b, -.2, .2);
        x.pan = p[mono] > .5 ? 0 : ((i >> 1) * .06 + .08) * (i & 1 ? 1 : -1);
        x.env = x.click = 1; x.phase = x.tick = 0; x.dropEnv = 1; x.burstLeft = std::max (1, (int)(sr * .0012)); x.floor = .35; x.sink = !linger; x.asleep = false; x.sleepy = sleep;
        if (p[mono] > .5) for (int k = 1; k < 8; k++) if (v[k].on) v[k].release ();
        x.control (p, bendRatio (), wheel);
    }
    void stop (int note) { for (Voice& x : v) if (x.on && x.held && x.note == note) { if (pedal) { x.held = false; x.wait = true; } else x.release (); } }
    void wipe () { for (Voice& x : v) x.clear (); tank.clear (); cL.clear (); cR.clear (); room.clear (); fL.clear (); fR.clear (); oL.clear (); oR.clear (); }

    void render (float* L, float* R, int len) {
        const int K = 8;
        if (rubSpeed > .001 || rubbing) { rubbing = rubSpeed > .001; for (Voice& x : v) if (x.on && x.gate) { x.touch = rubbing; x.speedTo = rubbing ? rubSpeed * 1.5 : 0; x.grip = rubGrip; } }
        if (!linger) for (Voice& x : v) x.sink = true;
        const double ten = clampd (clampd (p[tension], 0, 1) + wheel * .2, 0, 1), fb = clampd (p[feedback] + wheel * .12, 0, .97), level = std::pow (10.0, p[output] / 20), br = bendRatio ();
        for (int i = 0; i < len; i++) {
            tank.mix.to (p[mix]); tank.ten.to (ten); tank.fb.to (fb); const double c = color.to (p[contact]), g = gritG.to (p[grit]); room.amt.to (p[chamber]); room.size.to (p[size]);
            const double f = filt.to (p[filter]), af = std::fabs (f);
            if (n++ % K == 0) {
                for (Voice& x : v) if (x.on && !x.asleep) x.control (p, br, wheel);
                tank.control (K); cL.control (c, g); cR.control (c, g); room.control (K);
                if (af >= .004) { const double hz = f < 0 ? 160 * std::pow (112.5, 1 - af) : 28 * std::pow (150.0, af), Q = f < 0 ? af * .55 + .85 : af * .45 + .8; fL.tune (hz, Q); fR.tune (hz, Q); }
            }
            double l = 0, r = 0;
            for (Voice& x : v) if (x.on && !x.asleep) { const double s = x.run (p, wheel) * .7071; l += s * (1 - x.pan * .5); r += s * (1 + x.pan * .5); }
            tank.run (l, r); l = cL.run (l); r = cR.run (r); room.run (l, r);
            // (On the page this filter can run a few samples before it is first tuned, which leaves a tiny gap.
            // Here it starts from harmless values instead.)
            if (af >= .004) { const double a = clampd ((af - .004) / .046, 0, 1); fL.run (l); fR.run (r); l += ((f < 0 ? fL.lp : fL.hp) - l) * a; r += ((f < 0 ? fR.lp : fR.hp) - r) * a; }
            const double G = gainG.to (level); l = soft (oL.run (l * G)); r = soft (oR.run (r * G));
            if (killing > 0) { const double a = (double)--killing / killLen; l *= a; r *= a; if (!killing) { wipe (); l = r = 0; } }
            L[i] = (float)l; R[i] = (float)r;
        }
    }

    double sr = 48000; unsigned n = 0; Noise rng; Voice v[8]; SpringTank tank; Contact cL, cR; Chamber room; Glide color, gritG, filt, gainG; SVF fL, fR; DCBlock oL, oR;
    bool pedal = false, rubbing = false; long long count = 0; int killing = 0, killLen = 240, nq = 0; Ev q[64];
};
} // namespace rondzing
