// Dreun - kick drum synthesizer engine (header only, no dependencies)
//
// A real-time port of the sound engine in the browser page "Open Kick Groove" (source/ref/). The page
// renders each kick offline into a buffer and then plays the buffer; this engine computes the same
// samples one by one while they are played. The arithmetic follows the page's renderKick() line by
// line in double precision, so the same settings give the same kick (tools/dreun_reference.js and
// test_dreun.cpp compare the two sample by sample).
//
// NOT PORTED: Match, Evolve, Contour mode and Residual. They need a sample file to be loaded, and a
// plug-in without a window on the Maschine+ has no way to receive one.
//
// SIGNAL PATH OF ONE HIT
//
//   Osc 1: sine --> Texture (saw, fold, square, triangle, self FM, sync) --> amplitude envelope --+
//     its pitch: Sweep (start high, drop to Pitch), Drift, Bounce; Knock = a short FM burst        |
//   Osc 2: a second sine with its own envelope, at a ratio to Osc 1 or a fixed pitch -------------+
//   Noise 1: the click ---------------------------------------------------------------------------+
//   Noise 2: the tail ----------------------------------------------------------------------------+
//                                                                                                 |
//   sum --> + Shell (three comb resonators, like a drum shell) --> Bits (bit reduction)  <--------+
//       --> EQ (high-pass, two bells, low-pass with its own envelope) --> Saturation  (or swapped)
//       --> Level --> all hits summed --> Volume --> safety limiter --> out (mono, on both channels)
//
// A hit takes a snapshot of all knobs when it starts, as on the page: a knob you turn is heard from
// the next hit on. Only Volume, Limiter, Choke and Groove act at once.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>
#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

namespace dreun {

static const double kPi = 3.14159265358979323846;

// ================================================================== parameter table
// Every engine parameter of the page: its name there (key), the name on the Maschine display, range,
// default, unit and skew. Skew bends the knob: plain = min + (max - min) * position^skew, so a skew
// of 2 gives finer control at the low end. A parameter with options is a list.
// The order of this enum fixes the parameter ids in saved projects: only ever add at the end.
enum Id {
    osc1_level, osc1_pitch, osc1_phase, osc1_attack, osc1_hold, osc1_delay, osc1_decay, osc1_curve, osc1_break_level, osc1_break_time,
    osc2_level, osc2_ratio, osc2_hz, osc2_decay, osc2_curve, osc2_sweep,
    sw_depth, sw_time, sw_shape, sw_knee, sw_hold, sw_drift, sw_drift_time, sw_bounce,
    tx_saw, tx_fold, tx_square, tx_triangle, tx_selffm, tx_sync, tx_bits, tx_mix,
    kn_depth, kn_decay, kn_ratio, kn_sweep,
    n1_level, n1_tone, n1_decay, n1_filter, n1_freq, n1_slope, n1_q,
    n2_level, n2_tone, n2_decay, n2_filter, n2_freq, n2_q,
    sh_level, sh_pitch, sh_damping, sh_decay, sh_tone, sh_predelay, sh_pitchenv,
    hpf_f, eq1_f, eq1_g, eq1_q, eq2_f, eq2_g, eq2_q, lpf_f,
    fe_depth, fe_decay,
    sat_drive, sat_shape, sat_mix,
    out_level, transpose,
    vel_level, vel_noise, vel_decay, vel_depth, hpf_slope, lpf_slope, choke, chain, key_track, osc2_fixed, knock2, tex2,
    sh_r1on, sh_r2on, sh_r3on, shell_r2, shell_r3, shell_dir,
    kNumSound
};
struct Def { const char* key; const char* label; double min, max, def; const char* unit; double skew; bool whole; int nOpt; const char* opt[4]; };
#define DREUN_KNOB(key, label, lo, hi, def, unit, skew) {#key, label, lo, hi, def, unit, skew, false, 0, {}}
#define DREUN_SW(key, label, def) {#key, label, 0, 1, def, "", 1, false, 2, {"Off", "On"}}
static const Def kDefs[kNumSound] = {
    // Oscillator 1: the body
    DREUN_KNOB (osc1_level, "Body Level", 0, 100, 100, "%", 1), DREUN_KNOB (osc1_pitch, "Pitch", 0, 150, 60, "Hz", 1), DREUN_KNOB (osc1_phase, "Phase", 0, 360, 0, "deg", 1),
    DREUN_KNOB (osc1_attack, "Attack", 0, 200, 0, "ms", 2), DREUN_KNOB (osc1_hold, "Hold", 0, 100, 0, "ms", 1.5), DREUN_KNOB (osc1_delay, "Delay", 0, 100, 0, "ms", 1.5),
    DREUN_KNOB (osc1_decay, "Decay", 1, 1250, 350, "ms", 2), DREUN_KNOB (osc1_curve, "Curve", 0, 100, 0, "%", 1), DREUN_KNOB (osc1_break_level, "Break", 0, 100, 100, "%", 1),
    DREUN_KNOB (osc1_break_time, "Break Time", 1, 500, 50, "ms", 2),
    // Oscillator 2: a second sine
    DREUN_KNOB (osc2_level, "O2 Level", 0, 100, 0, "%", 1), DREUN_KNOB (osc2_ratio, "O2 Ratio", 0.25, 8, 2, "x", 2), DREUN_KNOB (osc2_hz, "O2 Hz", 0, 300, 60, "Hz", 1),
    DREUN_KNOB (osc2_decay, "O2 Decay", 1, 1250, 200, "ms", 2), DREUN_KNOB (osc2_curve, "O2 Curve", 0, 100, 0, "%", 1), DREUN_KNOB (osc2_sweep, "O2 Sweep", 0, 100, 100, "%", 1),
    // Sweep: the pitch envelope
    DREUN_KNOB (sw_depth, "Sweep", -48, 48, 28, "st", 1), DREUN_KNOB (sw_time, "Sweep Time", 0, 1000, 45, "ms", 2), DREUN_KNOB (sw_shape, "Shape", 0, 100, 65, "%", 1),
    DREUN_KNOB (sw_knee, "Knee", 0, 100, 0, "%", 1), DREUN_KNOB (sw_hold, "Sweep Hold", 0, 30, 0, "ms", 1), DREUN_KNOB (sw_drift, "Drift", -12, 48, 0, "st", 1),
    DREUN_KNOB (sw_drift_time, "Drift Time", 30, 1000, 225, "ms", 2), DREUN_KNOB (sw_bounce, "Bounce", 0, 100, 0, "%", 1),
    // Texture: waveshaping of Osc 1
    DREUN_KNOB (tx_saw, "Saw", 0, 100, 0, "%", 1), DREUN_KNOB (tx_fold, "Fold", 0, 100, 0, "%", 1), DREUN_KNOB (tx_square, "Square", 0, 100, 0, "%", 1),
    DREUN_KNOB (tx_triangle, "Triangle", 0, 100, 0, "%", 1), DREUN_KNOB (tx_selffm, "Self FM", -100, 100, 0, "%", 1), DREUN_KNOB (tx_sync, "Sync", 0, 100, 0, "%", 1),
    {"tx_bits", "Bits", 0, 16, 16, "bits", 1, true, 0, {}}, DREUN_KNOB (tx_mix, "Tex Mix", 0, 100, 100, "%", 1),
    // Knock: an FM burst on Osc 1
    DREUN_KNOB (kn_depth, "Knock", 0, 100, 0, "%", 1), DREUN_KNOB (kn_decay, "Knock Dec", 1, 80, 20, "ms", 1), DREUN_KNOB (kn_ratio, "Knock Ratio", 0.5, 8, 3.5, "x", 1),
    DREUN_KNOB (kn_sweep, "Knock Sweep", 0, 100, 100, "%", 1),
    // Noise 1: the click
    DREUN_KNOB (n1_level, "Click", 0, 150, 50, "%", 1), DREUN_KNOB (n1_tone, "Click Tone", -100, 100, 0, "%", 1), DREUN_KNOB (n1_decay, "Click Dec", 1, 20, 8, "ms", 1),
    {"n1_filter", "Click Filt", 0, 3, 0, "", 1, false, 4, {"Off", "LPF", "BPF", "HPF"}},
    DREUN_KNOB (n1_freq, "Click Freq", 100, 12000, 800, "Hz", 2), DREUN_KNOB (n1_slope, "Click Slope", 12, 48, 12, "dB/oct", 1), DREUN_KNOB (n1_q, "Click Q", 0.3, 10, 0.7, "", 2),
    // Noise 2: the tail
    DREUN_KNOB (n2_level, "Tail Level", 0, 100, 0, "%", 1), DREUN_KNOB (n2_tone, "Tail Tone", -100, 100, 0, "%", 1), DREUN_KNOB (n2_decay, "Tail Decay", 1, 2000, 350, "ms", 2),
    {"n2_filter", "Tail Filt", 0, 3, 0, "", 1, false, 4, {"Off", "LPF", "BPF", "HPF"}},
    DREUN_KNOB (n2_freq, "Tail Freq", 100, 12000, 800, "Hz", 2), DREUN_KNOB (n2_q, "Tail Q", 0.3, 10, 0.7, "", 2),
    // Shell: comb resonators
    DREUN_KNOB (sh_level, "Shell", 0, 100, 0, "%", 1), DREUN_KNOB (sh_pitch, "Shell Pitch", 40, 400, 141, "Hz", 2), DREUN_KNOB (sh_damping, "Shell Damp", 0, 100, 50, "%", 1),
    DREUN_KNOB (sh_decay, "Shell Dec", 0, 100, 35, "%", 1), DREUN_KNOB (sh_tone, "Shell Tone", -100, 100, 0, "%", 1), DREUN_KNOB (sh_predelay, "Predelay", 0, 50, 0, "ms", 1),
    DREUN_KNOB (sh_pitchenv, "Shell Env", 0, 100, 0, "%", 1),
    // EQ
    DREUN_KNOB (hpf_f, "HPF", 0, 10000, 0, "Hz", 2), DREUN_KNOB (eq1_f, "EQ1 Freq", 20, 2000, 100, "Hz", 2), DREUN_KNOB (eq1_g, "EQ1 Gain", -18, 18, 0, "dB", 1), DREUN_KNOB (eq1_q, "EQ1 Q", 0.2, 8, 0.7, "", 2),
    DREUN_KNOB (eq2_f, "EQ2 Freq", 100, 12000, 1000, "Hz", 2), DREUN_KNOB (eq2_g, "EQ2 Gain", -18, 18, 0, "dB", 1), DREUN_KNOB (eq2_q, "EQ2 Q", 0.2, 8, 0.7, "", 2), DREUN_KNOB (lpf_f, "LPF", 20, 20000, 20000, "Hz", 2),
    // Filter envelope: moves the low-pass
    DREUN_KNOB (fe_depth, "LPF Env", -4, 4, 0, "oct", 1), DREUN_KNOB (fe_decay, "LPF Env Dec", 1, 2000, 100, "ms", 2),
    // Saturation
    DREUN_KNOB (sat_drive, "Drive", 0, 100, 0, "%", 1), DREUN_KNOB (sat_shape, "Drive Shape", 0, 100, 0, "%", 1), DREUN_KNOB (sat_mix, "Drive Mix", 0, 100, 100, "%", 1),
    // Output
    DREUN_KNOB (out_level, "Level", 0, 200, 70, "%", 1), DREUN_KNOB (transpose, "Transpose", -12, 12, 0, "st", 1),
    // Kick settings: velocity, slopes, routing
    DREUN_KNOB (vel_level, "Vel>Level", 0, 100, 0, "%", 1), DREUN_KNOB (vel_noise, "Vel>Noise", 0, 100, 0, "%", 1), DREUN_KNOB (vel_decay, "Vel>Decay", 0, 100, 0, "%", 1), DREUN_KNOB (vel_depth, "Vel>Sweep", 0, 100, 0, "%", 1),
    {"hpf_slope", "HPF Slope", 0, 3, 1, "", 1, false, 4, {"6 dB", "12 dB", "18 dB", "24 dB"}},
    {"lpf_slope", "LPF Slope", 0, 3, 1, "", 1, false, 4, {"6 dB", "12 dB", "18 dB", "24 dB"}},
    DREUN_KNOB (choke, "Choke", 0, 100, 3, "ms", 1.5),
    {"chain", "Chain", 0, 1, 0, "", 1, false, 2, {"EQ>Drive", "Drive>EQ"}},
    DREUN_SW (key_track, "Key Track", 0),
    {"osc2_fixed", "O2 Mode", 0, 1, 0, "", 1, false, 2, {"Ratio", "Fixed Hz"}},
    DREUN_SW (knock2, "Knock>O2", 0), DREUN_SW (tex2, "Texture>O2", 0),
    DREUN_SW (sh_r1on, "Shell 1", 1), DREUN_SW (sh_r2on, "Shell 2", 1), DREUN_SW (sh_r3on, "Shell 3", 1),
    DREUN_KNOB (shell_r2, "Ratio 2", 1, 10, 1.594, "x", 2), DREUN_KNOB (shell_r3, "Ratio 3", 1, 10, 2.136, "x", 2),
    {"shell_dir", "Shell Mode", 0, 1, 0, "", 1, false, 2, {"Lower", "Higher"}},
};
#undef DREUN_KNOB
#undef DREUN_SW

// Knob position (0..1) <-> plain value, as on the page.
inline double toPlain (const Def& d, double n) {
    n = std::min (std::max (n, 0.0), 1.0);
    if (d.nOpt) return std::floor (n * (d.nOpt - 1) + 0.5);
    const double v = d.min + (d.max - d.min) * std::pow (n, d.skew);
    return d.whole ? std::floor (v + 0.5) : v;
}
inline double toNorm (const Def& d, double v) { return std::pow (std::min (std::max ((v - d.min) / (d.max - d.min), 0.0), 1.0), 1.0 / d.skew); }

// ================================================================== presets
// The page's seven presets. A preset is the default of every parameter plus these changes.
struct Change { int id; double v; };
struct Preset { const char* name; Change c[18]; };   // a list ends at the first {-1, 0}
static const int kNumPresets = 7;
static const Preset kPresets[kNumPresets] = {
    {"Default", {{-1, 0}}},
    {"Deep 909-ish", {{osc1_pitch, 50}, {sw_depth, 24}, {sw_time, 60}, {sw_shape, 55}, {osc1_decay, 480}, {osc1_curve, 30}, {n1_level, 30}, {n1_filter, 3}, {n1_freq, 3000}, {out_level, 80}, {-1, 0}}},
    {"Tech house", {{osc1_pitch, 52}, {osc1_decay, 280}, {osc1_curve, 40}, {sw_depth, 30}, {sw_time, 35}, {sw_shape, 70}, {kn_depth, 22}, {kn_ratio, 3.5}, {n1_level, 40}, {n1_filter, 2}, {n1_freq, 4200}, {n1_q, 1.2}, {sat_drive, 25}, {sat_mix, 70}, {hpf_f, 28}, {hpf_slope, 3}, {-1, 0}}},
    {"Hardgroove", {{osc1_pitch, 55}, {osc1_decay, 520}, {sw_depth, 36}, {sw_time, 50}, {sw_shape, 60}, {tx_fold, 30}, {tx_square, 35}, {sat_drive, 70}, {sat_shape, 40}, {eq1_f, 120}, {eq1_g, 4}, {eq1_q, 1.2}, {lpf_f, 7000}, {hpf_f, 32}, {out_level, 55}, {-1, 0}}},
    {"Knock shell", {{osc1_pitch, 58}, {osc1_decay, 300}, {sw_depth, 26}, {kn_depth, 60}, {kn_decay, 14}, {kn_ratio, 3.5}, {sh_level, 60}, {sh_pitch, 180}, {sh_decay, 55}, {sh_damping, 40}, {sh_pitchenv, 40}, {n1_level, 25}, {-1, 0}}},
    {"Long sub", {{osc1_pitch, 44}, {osc1_decay, 1100}, {osc1_curve, 60}, {sw_depth, 24}, {sw_time, 180}, {sw_shape, 40}, {sw_knee, 60}, {sw_drift, 3}, {sw_drift_time, 500}, {n1_level, 20}, {osc2_level, 15}, {osc2_ratio, 2}, {osc2_decay, 120}, {-1, 0}}},
    {"Min. click", {{osc1_pitch, 62}, {osc1_decay, 180}, {osc1_break_level, 40}, {osc1_break_time, 30}, {sw_depth, 40}, {sw_time, 18}, {sw_shape, 30}, {n1_level, 90}, {n1_decay, 3}, {n1_filter, 3}, {n1_freq, 6000}, {n1_slope, 24}, {-1, 0}}},
};
// Fill v[] with the plain values of a preset.
inline void loadPreset (int index, double* v) {
    for (int i = 0; i < kNumSound; i++) v[i] = kDefs[i].def;
    for (const Change* c = kPresets[std::min (std::max (index, 0), kNumPresets - 1)].c; c->id >= 0; c++) v[c->id] = c->v;
}

// ================================================================== building blocks
// The page's random generator (the classic drand48). Every hit starts it from the same seed, so the
// click is exactly the same on every hit.
struct Rng {
    uint64_t x = 0x1234ABCD330EULL;
    double uni () { x = (x * 0x5DEECE66DULL + 0xBULL) & 0xFFFFFFFFFFFFULL; return std::min ((double)(x >> 16) * 2.3283064e-10, 0.99999988); }
};

// exp(-t / tau) for steadily rising t. One multiplication per sample; the exact value is taken again
// every 64 samples so rounding errors cannot build up.
struct Decay {
    double tau = 1, mul = 0, v = 1; int left = 0;
    void set (double tauSec, double sr) { tau = tauSec; mul = std::exp (-1.0 / (tau * sr)); left = 0; v = 1; }
    double at (double t) {
        if (t <= 0) { left = 0; return 1.0; }
        if (left == 0) { v = std::exp (-t / tau); left = 63; } else { v *= mul; left--; }
        return v;
    }
};

// Second-order filter section with the usual cookbook coefficients.
struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    static double omega (double f, double sr) { return f < 10 ? 62.83185307 / sr : 2 * kPi * std::min (f, 0.45 * sr) / sr; }
    void norm (double B0, double B1, double B2, double A0, double A1, double A2) { b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0; }
    void peak (double f, double q, double g, double sr) {
        const double w = omega (f, sr), c = std::cos (w), A = std::pow (10.0, g / 40), al = std::sin (w) / (2 * std::max (q, 0.05));
        norm (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
    }
    void lowCS (double c, double sn, double q) { const double al = sn / (2 * q); norm ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al); }
    void low (double f, double q, double sr) { const double w = omega (f, sr); lowCS (std::cos (w), std::sin (w), q); }
    void high (double f, double q, double sr) { const double w = omega (f, sr), c = std::cos (w), al = std::sin (w) / (2 * q); norm ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al); }
};

// Noise source with the page's state-variable filter (off, low-, band- or high-pass; 12 to 48 dB per
// octave, slopes in between are mixed) and a tilt control (Tone).
struct Noise {
    double lo[4] = {}, bp[4] = {}, tilt = 0;
    static double coef (double hz, double sr) { const double w = hz < 20 ? 62.83185307 : std::min (hz, 16000.0) * kPi; return 2 * std::sin (w / (2 * sr)); }
    double tick (Rng& rng, int mode, double f, double q, double slope, double tone) {
        double x = rng.uni () * 2 - 1;
        if (mode == 2) {
            q = std::max (q, 0.3);
            const double d = std::min (std::max (1 / q, 0.1), 3.3), l = lo[0] + f * bp[0], h = x - l - d * bp[0], b = f * h + bp[0];
            lo[0] = l; bp[0] = b; x = b * std::sqrt (q) * 1.6;
        } else if (mode == 1 || mode == 3) {
            const double st = std::min (std::max (slope / 12, 1.0), 4.0);
            const int n = std::max (1, std::min ((int)std::floor (st), 4));
            const double frac = std::min (std::max (st - n, 0.0), 1.0);
            const int nr = std::min (n + (frac > 0.001 ? 1 : 0), 4);
            double y = x, prev = x;
            for (int i = 0; i < nr; i++) {
                const double l = lo[i] + f * bp[i], h = y - l - 1.4142 * bp[i], b = f * h + bp[i];
                lo[i] = l; bp[i] = b; prev = y; y = mode == 1 ? l : h;
            }
            if (nr > n) y = prev + (y - prev) * frac;
            if (mode == 1) y *= std::min (std::sqrt (std::max (1 / std::max (f, 0.01), 1.0)), 4.0);   // make up for the lost level
            x = y;
        }
        tilt += (x - tilt) * 0.08;
        if (tone < -0.001) x += (-3 * tone) * tilt; else if (tone > 0.001) x += (-1.1 * tone) * tilt;
        return x;
    }
};

// Texture: turns the sine into something rougher. Each shaper is skipped while its knob is at zero.
struct TextureSet { double saw, fold, sq, tri, fm, sync, mix; };
struct Texture {
    double prev = 0, sync = 0, fb = 0;
    double run (const TextureSet& T, double phase, double inst, double plain, double sr) {
        if (T.sync > 0.001) { const double base = phase < prev ? 0 : sync; sync = base + (1.5 + 2.5 * T.sync) * inst * 1.013 / sr; prev = phase; }
        double ph = phase;
        if (T.saw > 0.001) ph = std::pow (std::min (std::max (ph, 0.0), 1.0), 1 - 0.75 * T.saw);
        double y = std::sin (2 * kPi * ph + 2.5 * T.fm * fb); fb = (fb + y) * 0.5;
        if (T.sync > 0.001) y = y * (1 - 0.6 * T.sync) + std::sin (2 * kPi * sync) * T.sync * 0.85;
        if (T.fold > 0.001) y = (1 - T.fold) * y + T.fold * std::sin (kPi / 2 * y * (1 + 5 * T.fold));
        if (T.sq > 0.001) { const double g = 1 + 6 * T.sq; y = (1 - T.sq) * y + T.sq * std::tanh (y * g) / std::tanh (g); }
        if (T.tri > 0.001) y = (1 - T.tri) * y + T.tri * (2 / kPi) * std::asin (std::max (-1.0, std::min (1.0, std::sin (2 * kPi * ph))));
        return T.mix * y + (1 - T.mix) * plain;
    }
};

// Amplitude envelope: an exponential fall, blended toward a straight line by Curve; Break lets the
// level drop quickly to a fraction first, for a short attack on top of a softer body.
struct AmpEnv {
    double dec = 1, curve = 0, bl = 1; Decay e, b;
    void set (double decSec, double c, double breakLevel, double breakTime, double sr) { dec = decSec; curve = c; bl = breakLevel; e.set (decSec, sr); b.set (std::max (breakTime * 0.33, 1e-4), sr); }
    double at (double t) {
        double v = e.at (t);
        if (curve > 0.001) v = v * (1 - curve) + std::max (1 - t / (3 * dec), 0.0) * curve;
        if (bl < 0.999) v *= bl + (1 - bl) * b.at (t);
        return v;
    }
};

// Pitch envelope in octaves above the settled pitch: the sweep, the slow drift and the bounce.
struct Sweep {
    double depth = 0, time = 1, hold = 0, knee = 0, expo = 1, drift = 0, bounce = 0; Decay dr, bo;
    void set (const double* P, double d, double sr) {
        depth = d; time = std::max (P[sw_time] / 1000, 0.001); hold = P[sw_hold] / 1000; knee = P[sw_knee] / 100 * 0.75;
        expo = std::pow (2.0, (P[sw_shape] / 100 - 0.5) * 4); drift = P[sw_drift]; bounce = P[sw_bounce] / 100;
        dr.set (std::max (P[sw_drift_time] / 1000, 0.03), sr); bo.set (std::min (std::max (time * 1.5, 0.03), 0.09), sr);
    }
    double at (double t) {
        double out = 0;
        if (std::fabs (depth) > 0.01) {
            const double x = (t - hold) / time; double u;
            if (knee < 0.001 || x <= 1 - knee) u = std::min (std::max (x, 0.0), 1.0);
            else if (x >= 1 + knee) u = 1; else u = x + (x - (1 - knee)) * (x - (1 - knee)) / (-4 * knee);
            if (u != 1) out += depth * (1 - std::pow (u, expo)) / 12;   // at u = 1 the sweep has arrived
        }
        if (std::fabs (drift) > 0.01) out += drift * (1 - dr.at (t)) / -12;
        if (bounce > 0.001) out += bounce * 3 * bo.at (t) * std::sin (t * 2 * kPi * 16) / 12;
        return out;
    }
};

// ================================================================== one hit
class Voice {
public:
    bool on = false;
    long long age = 0;       // order of starting, to find the oldest voice

    // Start a hit. P = plain values of all knobs, v = velocity 0..1, note = MIDI note (for Key Track).
    void start (const double* P, double v, int note, double sampleRate) {
        sr = sampleRate; i = 0; on = true; fadeOut = 0; g = 1;
        const double velLevel = 1 - (1 - v) * P[vel_level] / 100, velNoise = 1 - (1 - v) * P[vel_noise] / 100;
        const double velDecay = std::max (1 - (1 - v) * P[vel_decay] / 100, 0.1), depth = P[sw_depth] * (1 - (1 - v) * P[vel_depth] / 100);
        const double kt = P[key_track] > 0.5 ? std::pow (2.0, (note - 60) / 12.0) : 1, tr = std::pow (2.0, P[transpose] / 12);
        f0 = P[osc1_pitch] * tr * kt; f2 = P[osc2_fixed] > 0.5 ? P[osc2_hz] * tr * kt : P[osc2_ratio] * f0;
        sweep1.set (P, depth, sr); sweep2.set (P, depth, sr);
        o1on = P[osc1_level] > 0.05 && f0 > 0.5; o2on = P[osc2_level] > 0.05 && f2 > 0.5;
        n1on = P[n1_level] > 0.05; n2on = P[n2_level] > 0.05; shOn = P[sh_level] > 0.1;
        // ---- length: eight times the longest decay, at most four seconds
        const double o1dec = std::max (P[osc1_decay] / 1000, 0.001) * velDecay, o2dec = std::max (P[osc2_decay] / 1000, 0.001) * velDecay;
        const double n1dec = std::max (P[n1_decay] / 1000, 1e-4), n2dec = std::max (P[n2_decay] / 1000, 1e-4);
        double tail = 0.001;
        if (o1on) tail = std::max (tail, 8 * o1dec);
        if (o2on) tail = std::max (tail, 8 * o2dec);
        if (n1on) tail = std::max (tail, 8 * n1dec);
        if (n2on) tail = std::max (tail, 8 * n2dec);
        double dur = P[osc1_attack] / 1000 + P[osc1_delay] / 1000 + P[osc1_hold] / 1000 + tail + (shOn ? 0.4 : 0) + (std::fabs (P[sw_drift]) > 0.01 ? 0.2 : 0);
        dur = std::min (std::max (dur, 0.05), 4.0);
        N = (int)std::floor (dur * sr); fade = std::min ((int)std::floor (0.004 * sr), N);
        // ---- oscillators
        T = {P[tx_saw] / 100, P[tx_fold] / 100, P[tx_square] / 100, P[tx_triangle] / 100, P[tx_selffm] / 100, P[tx_sync] / 100, P[tx_mix] / 100};
        tx1 = Texture (); tx2 = Texture (); texOn2 = P[tex2] > 0.5; kn2 = P[knock2] > 0.5;
        ph1 = P[osc1_phase] / 360; ph2 = 0; kph = 0; kd0 = P[kn_depth] / 100 * 2; knDec.set (std::max (P[kn_decay] / 1000, 0.001), sr); knRatio = P[kn_ratio]; knSweep = P[kn_sweep] / 100;
        o1g = P[osc1_level] / 100; o2g = P[osc2_level] / 100; att = P[osc1_attack] / 1000; del = P[osc1_delay] / 1000; hold = P[osc1_hold] / 1000; sw2 = P[osc2_sweep] / 100;
        env1.set (o1dec, P[osc1_curve] / 100, P[osc1_break_level] / 100, std::max (P[osc1_break_time] / 1000, 0.001), sr);
        env2.set (o2dec, P[osc2_curve] / 100, 1, 1, sr);
        // ---- noise
        rng = Rng (); nz1 = Noise (); nz2 = Noise ();
        n1mode = (int)P[n1_filter]; n2mode = (int)P[n2_filter]; n1f = Noise::coef (P[n1_freq], sr); n2f = Noise::coef (P[n2_freq], sr);
        n1Q = n1mode == 2 ? P[n1_q] : 0.7071; n1sl = n1mode == 2 ? 12 : P[n1_slope]; n2Q = P[n2_q]; n1t = P[n1_tone] / 100; n2t = P[n2_tone] / 100;
        n1g = P[n1_level] / 100 * velNoise; n2g = P[n2_level] / 100 * velNoise; n1env.set (n1dec, sr); n2env.set (n2dec, sr);
        // ---- shell: three delay lines with damped feedback
        if (shOn) { std::memset (sb, 0, sizeof (sb)); std::memset (pre, 0, sizeof (pre)); }
        slp[0] = slp[1] = slp[2] = 0; stilt = 0; preD = (int)std::floor (std::min (std::max (P[sh_predelay] / 1000 * sr, 0.0), 4000.0));
        const double per = P[sh_pitch] < 40 ? 25 : 1000 / std::min (P[sh_pitch], 400.0);
        const double r2 = std::min (std::max (P[shell_r2], 1.0), 10.0), r3 = std::min (std::max (P[shell_r3], 1.0), 10.0);
        periods[0] = per; periods[1] = P[shell_dir] > 0.5 ? per / r2 : per * r2; periods[2] = P[shell_dir] > 0.5 ? per / r3 : per * r3;
        shMask[0] = P[sh_r1on] > 0.5; shMask[1] = P[sh_r2on] > 0.5; shMask[2] = P[sh_r3on] > 0.5;
        shCoef = 1 - 0.92 * P[sh_damping] / 100; shFb = P[sh_decay] / 100 * 0.85; shTone = P[sh_tone] / 100; shEnv = P[sh_pitchenv] / 100; shG = P[sh_level] / 100; shBend.set (0.06, sr);
        // ---- bit reduction
        const int bits = (int)std::floor (P[tx_bits] + 0.5); bitQ = std::pow (2.0, std::max (bits, 0)); bitsOn = bits < 16 && T.mix > 0.001;
        // ---- EQ. Slopes: 6 dB = one one-pole, 12 = one biquad, 18 = both, 24 = two biquads
        const int hs = (int)P[hpf_slope], ls = (int)P[lpf_slope];
        nHp = 0; nLp = 0; hp1on = lp1on = false; hp1 = lp1 = 0;
        if (P[hpf_f] > 21) {
            nHp = stages (hs); for (int k = 0; k < nHp; k++) { hp[k] = Biquad (); hp[k].high (P[hpf_f], stageQ (nHp, k), sr); }
            if (hs == 0 || hs == 2) { hp1on = true; hp1a = std::exp (-2 * kPi * std::min (P[hpf_f], 0.45 * sr) / sr); }
        }
        eq1on = std::fabs (P[eq1_g]) > 0.05; if (eq1on) { eq1 = Biquad (); eq1.peak (P[eq1_f], P[eq1_q], P[eq1_g], sr); }
        eq2on = std::fabs (P[eq2_g]) > 0.05; if (eq2on) { eq2 = Biquad (); eq2.peak (P[eq2_f], P[eq2_q], P[eq2_g], sr); }
        feOn = std::fabs (P[fe_depth]) > 0.01; lpOn = P[lpf_f] < 19500 || feOn; lpF = P[lpf_f]; feDepth = P[fe_depth]; feEnv.set (std::max (P[fe_decay] / 1000, 0.001), sr);
        if (lpOn) {
            nLp = stages (ls); for (int k = 0; k < nLp; k++) { lp[k] = Biquad (); lp[k].low (std::min (std::max (lpF, 40.0), 19500.0), stageQ (nLp, k), sr); }
            lp1on = ls == 0 || ls == 2; lp1a = pole (lpF);
        }
        // ---- saturation and output level
        satOn = P[sat_drive] > 0.1; sg = 1 + 20 * std::pow (P[sat_drive] / 100, 2.0); sth = std::tanh (sg); ss = P[sat_shape] / 100; sm = P[sat_mix] / 100;
        satFirst = P[chain] > 0.5; outG = velLevel * P[out_level] / 100;
    }
    // Fade out over the given number of samples because a new hit starts. A fade already running goes on.
    void chokeIn (int samples) { if (fadeOut == 0) fadeOut = 1.0 / std::max (samples, 1); }

    // Add n samples of this hit to out.
    void render (double* out, int n) {
        for (int k = 0; k < n; k++) {
            if (i >= N || g <= 0) { on = false; return; }
            double x = sample ();
            if (N - 1 - i < fade) x *= (double)(N - 1 - i) / fade;   // the last 4 ms fade to silence
            i++;
            out[k] += x * g;
            g -= fadeOut;
        }
    }
    int length () const { return N; }

private:
    static int stages (int slope) { return slope == 0 ? 0 : slope == 3 ? 2 : 1; }
    static double stageQ (int n, int k) { return n == 1 ? 0.7071 : (k == 0 ? 0.5412 : 1.3065); }
    double pole (double fc) const { return std::exp (-2 * kPi * std::min (std::min (std::max (fc, 40.0), 19500.0), 0.45 * sr) / sr); }

    double eq (double x, double t) {
        for (int k = 0; k < nHp; k++) x = hp[k].run (x);
        if (hp1on) { hp1 = (1 - hp1a) * x + hp1a * hp1; x -= hp1; }
        if (eq1on) x = eq1.run (x);
        if (eq2on) x = eq2.run (x);
        if (lpOn) {
            if (feOn) {   // the envelope moves the cutoff on every sample
                const double fc = std::min (std::max (lpF * std::pow (2.0, feDepth * feEnv.at (t)), 40.0), 19500.0);
                if (nLp) { const double w = Biquad::omega (fc, sr), c = std::cos (w), s = std::sin (w); for (int k = 0; k < nLp; k++) lp[k].lowCS (c, s, stageQ (nLp, k)); }
                if (lp1on) lp1a = pole (fc);
            }
            for (int k = 0; k < nLp; k++) x = lp[k].run (x);
            if (lp1on) { lp1 = (1 - lp1a) * x + lp1a * lp1; x = lp1; }
        }
        return x;
    }
    // Between a soft curve (Shape 0) and hard clipping (Shape 100).
    double sat (double x) const {
        if (!satOn) return x;
        const double hard = std::max (-1.0, std::min (1.0, sg * x)), soft = std::tanh (sg * x) / sth;
        return (1 - sm) * x + sm * (ss * hard + (1 - ss) * soft);
    }

    // The next sample of the hit, before the closing fade.
    double sample () {
        const double t = i / sr, t1 = t - del;   // Osc 1 can start later than the rest (Delay)
        const double lpo = sweep1.at (std::max (t1, 0.0)), pm = lpo == 0 ? 1 : std::pow (2.0, lpo);
        double kfac = 1;                         // Knock: a fast wobble of the pitch that dies out
        if (kd0 > 1e-4) {
            kfac = 1 + std::sin (2 * kPi * kph) * kd0 * knDec.at (t);
            kph += knRatio * f0 * (1 + (pm - 1) * knSweep) / sr; kph -= std::floor (kph);
        }
        double x = 0;
        if (o1on && t1 >= 0) {
            const double inst = f0 * pm;
            ph1 += inst * kfac / sr; ph1 -= std::floor (ph1);
            const double plain = std::sin (2 * kPi * ph1), y = tx1.run (T, ph1, inst, plain, sr);
            double e = env1.at (std::max (t1 - hold, 0.0));
            if (att > 0.0005) { const double a = std::min (std::max (t1 / att, 0.0), 1.0); e *= a * a; }
            x += y * e * o1g;
        }
        if (o2on) {
            const double pm2 = sw2 > 1e-4 ? std::pow (2.0, sweep2.at (t) * sw2) : 1, inst2 = f2 * pm2;
            ph2 += inst2 * (kn2 ? kfac : 1) / sr; ph2 -= std::floor (ph2);
            double y2 = std::sin (2 * kPi * ph2); if (texOn2) y2 = tx2.run (T, ph2, inst2, y2, sr);
            x += y2 * env2.at (t) * o2g;
        }
        if (n1on) x += nz1.tick (rng, n1mode, n1f, n1Q, n1sl, n1t) * n1g * n1env.at (t);
        if (n2on) x += nz2.tick (rng, n2mode, n2f, n2Q, 12, n2t) * n2g * n2env.at (t);
        if (shOn) {
            pre[i & (kPre - 1)] = (float)x; const double exc = pre[(i - preD) & (kPre - 1)];
            const double bend = 1 + shEnv * 0.5 * shBend.at (t); double acc = 0; int cnt = 0;
            for (int k = 0; k < 3; k++) {
                if (!shMask[k]) continue;
                const double d = std::min (std::max (periods[k] * 0.001 * sr / bend, 2.0), 8000.0); const int di = (int)d; const double fr = d - di;
                const double s0 = sb[k][(i - di) & (kShell - 1)], s1 = sb[k][(i - di - 1) & (kShell - 1)], r = s0 + (s1 - s0) * fr;
                acc += r; cnt++; slp[k] += (r * shFb - slp[k]) * shCoef; sb[k][i & (kShell - 1)] = (float)(slp[k] + exc);
            }
            acc /= std::max (cnt, 1); stilt += (acc - stilt) * 0.08;
            if (shTone < -0.001) acc += -2 * shTone * stilt; else if (shTone > 0.001) acc -= shTone * stilt;
            x += shG * acc * 0.8;
        }
        if (bitsOn) x = (1 - T.mix) * x + T.mix * (std::floor (x * bitQ + 0.5) / bitQ);
        x = (satFirst ? eq (sat (x), t) : sat (eq (x, t))) * outG;
        return (x == x && std::fabs (x) < 1e6) ? x : 0;   // never let a bad number out
    }

    static const int kShell = 8192, kPre = 4096;
    double sr = 48000, f0 = 60, f2 = 120, g = 1, fadeOut = 0; int i = 0, N = 0, fade = 0;
    bool o1on = false, o2on = false, n1on = false, n2on = false, shOn = false, texOn2 = false, kn2 = false;
    Sweep sweep1, sweep2; AmpEnv env1, env2; Decay knDec, n1env, n2env, shBend, feEnv; TextureSet T {}; Texture tx1, tx2; Rng rng; Noise nz1, nz2;
    double ph1 = 0, ph2 = 0, kph = 0, kd0 = 0, knRatio = 1, knSweep = 1, o1g = 1, o2g = 0, att = 0, del = 0, hold = 0, sw2 = 1;
    int n1mode = 0, n2mode = 0; double n1f = 0, n2f = 0, n1Q = 1, n2Q = 1, n1sl = 12, n1t = 0, n2t = 0, n1g = 0, n2g = 0;
    float sb[3][kShell], pre[kPre]; double slp[3] = {}, stilt = 0, periods[3] = {}, shCoef = 1, shFb = 0, shTone = 0, shEnv = 0, shG = 0; bool shMask[3] = {}; int preD = 0;
    double bitQ = 1; bool bitsOn = false;
    Biquad hp[2], lp[2], eq1, eq2; int nHp = 0, nLp = 0; bool hp1on = false, lp1on = false, eq1on = false, eq2on = false, feOn = false, lpOn = false;
    double hp1 = 0, lp1 = 0, hp1a = 0, lp1a = 0, lpF = 20000, feDepth = 0;
    bool satOn = false, satFirst = false; double sg = 1, sth = 1, ss = 0, sm = 1, outG = 1;
};

// ================================================================== the instrument
class Engine {
public:
    double p[kNumSound];            // plain values of the sound knobs; read when a hit starts
    double volume = 0.5011872336;   // linear gain (-6 dB, the page's default)
    double velVar = 0;              // 0..80: every hit is up to this many velocity steps softer, at random
    bool groove = false;            // play a kick on every beat while the host runs
    bool limiter = true;            // keep peaks under -1 dBFS

    Engine () { loadPreset (0, p); reset (); }
    void setSampleRate (double s) { sr = s > 1000 ? s : 48000; }
    void reset () { for (Voice& v : voices) v.on = false; nq = 0; lim = 0; volNow = volume; since = 1 << 30; wasPlaying = false; }

    // Any MIDI note plays the kick; the note number only matters with Key Track. offset = position in
    // the next block.
    void noteOn (int note, double vel, int offset) { if (nq < kQueue) { q[nq].note = note; q[nq].vel = vel; q[nq].at = std::max (offset, 0); nq++; } }
    int activeVoices () const { int n = 0; for (const Voice& v : voices) n += v.on; return n; }

    // Render n samples (n <= kMax). playing / ppq / tempo come from the host. Returns false if silent.
    static const int kMax = 512;
    bool process (float* outL, float* outR, int n, bool playing, double ppq, double tempo) {
#if defined(__SSE2__)
        // Treat numbers too small to hear as zero: they would make the processor very slow. The host's
        // own setting is put back at the end.
        const unsigned int oldCsr = _mm_getcsr (); _mm_setcsr (oldCsr | 0x8040);
#endif
        if (groove) beat (n, playing, ppq, tempo);
        wasPlaying = playing; expect = ppq + n * tempo / (60.0 * sr); since = std::min (since + n, 1 << 30);
        std::fill (buf, buf + n, 0.0);
        // the block is cut at every new hit
        int pos = 0; bool any = false;
        while (pos < n) {
            int next = n, which = -1;
            for (int k = 0; k < nq; k++) if (q[k].at < next) { next = q[k].at; which = k; }
            next = std::max (next, pos);
            if (next > pos) { for (Voice& v : voices) if (v.on) { any = true; v.render (buf + pos, next - pos); } pos = next; }
            if (which >= 0) { hit (q[which].note, q[which].vel); any = true; for (int k = which; k + 1 < nq; k++) q[k] = q[k + 1]; nq--; }
        }
        for (int k = 0; k < nq; k++) q[k].at -= n;   // events beyond this chunk
        const double kv = 1 - std::exp (-1 / (0.02 * sr)), rel = std::exp (-1 / (0.08 * sr)), top = 0.8912509381;
        for (int k = 0; k < n; k++) {
            volNow += (volume - volNow) * kv;
            double x = buf[k] * volNow;
            if (limiter) { lim = std::max (std::fabs (x), lim * rel); if (lim > top) x *= top / lim; }   // instant attack, 80 ms release
            outL[k] = outR[k] = (float)x;
        }
#if defined(__SSE2__)
        _mm_setcsr (oldCsr);
#endif
        return any;
    }

private:
    // Start a hit in a free voice (or the oldest) and fade the earlier ones out over the Choke time.
    void hit (int note, double vel) {
        if (velVar > 0) {   // as on the page: random, then rounded to steps of 8
            const double v = std::min (127.0, std::max (1.0, vel * 127 - hum.uni () * velVar));
            vel = std::max (1.0, std::floor (v / 8 + 0.5) * 8) / 127;
        }
        const int ch = (int)(std::max (p[choke] / 1000, 0.0005) * sr);
        Voice* use = nullptr;
        for (Voice& v : voices) { if (v.on) v.chokeIn (ch); else if (!use) use = &v; }
        if (!use) { use = &voices[0]; for (Voice& v : voices) if (v.age < use->age) use = &v; }
        use->start (p, vel, note, sr); use->age = ++count;
    }
    // Groove: queue a hit for every whole quarter note inside this chunk. A beat that falls on the seam
    // between two chunks could be seen twice; "since" prevents that, unless the host jumped (a loop).
    void beat (int n, bool playing, double ppq, double tempo) {
        if (!playing || tempo < 1) return;
        const double inc = tempo / (60.0 * sr);
        if (!wasPlaying || std::fabs (ppq - expect) > 0.01) since = 1 << 30;
        for (double k = std::ceil (ppq - 1e-4); k < ppq + n * inc; k += 1) {
            const int at = std::min (n - 1, std::max (0, (int)std::lround ((k - ppq) / inc)));
            if (since < 0.25 / inc) continue;
            noteOn (60, 1.0, at); since = -at;
        }
    }

    struct Ev { int note; double vel; int at; };
    static const int kVoices = 6, kQueue = 64;   // six: with a 100 ms Choke a fast roll overlaps several hits
    Voice voices[kVoices]; Ev q[kQueue]; int nq = 0; double buf[kMax];
    double sr = 48000, volNow = 0.5, lim = 0, expect = 0; int since = 1 << 30; bool wasPlaying = false; long long count = 0; Rng hum;
};

} // namespace dreun
