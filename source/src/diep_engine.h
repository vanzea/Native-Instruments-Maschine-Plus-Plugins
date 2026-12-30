// Diep - monophonic bass synthesizer built on the principle of the TR-808 bass drum (header only)
//
// THE IDEA
// The 808 bass drum is one resonator (a "bridged-T" network in a feedback loop) that is hit by a 1 ms
// pulse. After the hit it rings as an almost pure sine. Three things make it a kick:
//   - for about the first 6 ms a transistor retunes the resonator more than an octave higher (Punch)
//   - feedback decides how long it rings (Decay)
//   - the pulse itself leaks to the output through a low-pass (Click, ClickTone)
// plus a slight fall of the pitch as the note dies away (Sigh). See K.J. Werner, J.S. Abel, J.O. Smith,
// "A Physically-Informed, Circuit-Bendable, Digital Model of the Roland TR-808 Bass Drum Circuit",
// DAFx-14. This engine models that behaviour, not the circuit part by part.
//
// The resonator here is a rotating vector: length a, direction (c, s). A pulse adds to the vector, the
// rotation speed is the pitch, shrinking is the decay. If it does not shrink it is a perfect sine
// oscillator, so the same thing is also the gated sine bass (Gate = Hold, Sustain up).
//
// DISTORTION THAT LEAVES THE LOWS ALONE
// Input to the distortion is a * sin(phase), and a and phase are known. For such an input the output
// of a distortion curve D is a sum of a constant, a sine at the same pitch and overtones. The size of
// the constant and of that sine depend only on (gain * a) and are worked out in advance (Table). So
//   overtones = D(gain * a * sin) - constant - fundamental
// holds exactly what the distortion ADDS. It is filtered and mixed under the untouched sine. No
// crossover filter, no phase shift, no lag. With Lock off the distortion is an ordinary one.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace diep {
static const double kPi = 3.14159265358979323846;

enum Id { pGate, pTune, pGlide, pAttack, pDecay, pSustain, pRelease, pVolume,
          pPunch, pPunchTime, pSigh, pClick, pClickTone, pRetrig, pVelLevel, pVelPunch,
          pDrive, pType, pBias, pDirt, pSquash, pEdge, pBite, pLock, kNumParams };
enum Curve { LIN, SQR, LOG, LIST };
struct Def { const char* name; double lo, hi, def; const char* unit; Curve curve; };
static const Def kDefs[kNumParams] = {
    // page 1: the note
    {"Gate", 0, 1, 0, "Hold|One-shot", LIST}, {"Tune", -24, 24, 0, "st", LIN}, {"Glide", 0, 1000, 60, "ms", SQR}, {"Attack", 0, 500, 0, "ms", SQR},
    {"Decay", 0.05, 10, 1.5, "s", LOG}, {"Sustain", 0, 100, 100, "%", LIN}, {"Release", 0.01, 3, 0.08, "s", LOG}, {"Volume", -40, 6, -6, "dB", LIN},
    // page 2: the kick
    {"Punch", 0, 36, 0, "st", LIN}, {"DiveTime", 1, 200, 6, "ms", LOG}, {"Sigh", 0, 5, 0, "st", LIN}, {"Click", 0, 100, 0, "%", LIN},
    {"ClickTone", 200, 8000, 1500, "Hz", LOG}, {"Retrig", 0, 1, 0, "Clean|Analog", LIST}, {"Vel>Level", 0, 100, 50, "%", LIN}, {"Vel>Punch", 0, 100, 30, "%", LIN},
    // page 3: the dirt
    {"Drive", 0, 100, 0, "%", LIN}, {"Type", 0, 4, 0, "Warm|Hard|Fold|Octave|Crush", LIST}, {"Bias", -100, 100, 0, "%", LIN}, {"Dirt", 0, 100, 60, "%", LIN},
    {"Squash", 0, 100, 0, "%", LIN}, {"Edge", 100, 16000, 6000, "Hz", LOG}, {"Bite", 0, 100, 0, "%", LIN}, {"Lock", 0, 1, 1, "Off|On", LIST},
};
inline double toPlain (int id, double n) {
    const Def& d = kDefs[id]; n = std::min (1.0, std::max (0.0, n));
    if (d.curve == LIST) return std::floor (n * d.hi + 0.5);
    if (d.curve == SQR) return d.lo + (d.hi - d.lo) * n * n;
    if (d.curve == LOG) return d.lo * std::pow (d.hi / d.lo, n);
    return d.lo + (d.hi - d.lo) * n;
}

inline double toNorm (int id, double v) {      // the inverse
    const Def& d = kDefs[id];
    return d.curve == LIST ? v / d.hi : d.curve == SQR ? std::sqrt (v / d.hi) : d.curve == LOG ? std::log (v / d.lo) / std::log (d.hi / d.lo) : (v - d.lo) / (d.hi - d.lo);
}

// ================================================================== presets, the same as on the browser page
// A preset is the default of every parameter plus these changes. None of them changes Volume.
struct Change { int id; double v; };
struct Preset { const char* name; Change c[14]; };     // a list ends at {-1, 0}
static const int kNumPresets = 10;
static const Preset kPresets[kNumPresets] = {
    {"Pure sine", {{-1, 0}}},
    {"Class. kick", {{pGate, 1}, {pDecay, .9}, {pPunch, 16}, {pSigh, .4}, {pClick, 35}, {pClickTone, 1800}, {-1, 0}}},
    {"Long 808", {{pGate, 1}, {pGlide, 140}, {pDecay, 4}, {pPunch, 16}, {pSigh, .5}, {pClick, 20}, {pDrive, 22}, {pDirt, 35}, {pSquash, 35}, {pEdge, 2500}, {-1, 0}}},
    {"Kick bass", {{pDecay, .6}, {pSustain, 35}, {pRelease, .06}, {pPunch, 19}, {pPunchTime, 9}, {pClick, 30}, {pDrive, 30}, {pDirt, 45}, {pSquash, 40}, {pEdge, 1800}, {-1, 0}}},
    {"Warm growl", {{pDecay, 2}, {pSustain, 70}, {pPunch, 7}, {pDrive, 48}, {pBias, 35}, {pDirt, 55}, {pSquash, 60}, {pEdge, 900}, {pBite, 45}, {-1, 0}}},
    {"Raw fuzz", {{pDecay, 2.5}, {pSustain, 80}, {pPunch, 12}, {pClick, 25}, {pDrive, 78}, {pType, 1}, {pBias, 30}, {pDirt, 60}, {pSquash, 80}, {pEdge, 3200}, {pBite, 25}, {-1, 0}}},
    {"Fold. steel", {{pDecay, 1.6}, {pSustain, 30}, {pPunch, 12}, {pDrive, 72}, {pType, 2}, {pBias, 20}, {pDirt, 50}, {pEdge, 4500}, {pBite, 20}, {-1, 0}}},
    {"Split oct.", {{pDecay, 2}, {pSustain, 60}, {pPunch, 12}, {pDrive, 55}, {pType, 3}, {pDirt, 50}, {pEdge, 1400}, {pBite, 50}, {-1, 0}}},
    {"Broken cone", {{pDecay, 3}, {pSustain, 60}, {pPunch, 16}, {pClick, 20}, {pDrive, 66}, {pType, 4}, {pBias, -45}, {pDirt, 55}, {pSquash, 70}, {pEdge, 5000}, {-1, 0}}},
    {"Dive bomb", {{pGate, 1}, {pDecay, 5}, {pPunch, 36}, {pPunchTime, 130}, {pSigh, 2}, {pClick, 30}, {pDrive, 62}, {pType, 1}, {pDirt, 50}, {pSquash, 70}, {pEdge, 2200}, {-1, 0}}},
};

// ================================================================== distortion curves
// Input v = gain * signal; every curve gives 0 for 0.
inline double curve (int type, double v) {
    switch (type) {
        case 0: return std::tanh (v);                                          // Warm
        case 1: return std::max (-1.0, std::min (1.0, v));                     // Hard
        case 2: return std::sin (0.5 * kPi * v);                               // Fold
        case 3: return 2 * std::tanh (std::fabs (v));                          // Octave: rectifier, no fundamental of its own
        default: return std::floor (std::tanh (v) * 3 + 0.5) / 3;              // Crush: seven steps
    }
}
// The gain that Drive = 100 % stands for, in dB. Fold and Crush get wild earlier.
inline double driveDb (int type) { return type == 2 ? 22 : type == 4 ? 30 : 42; }

// What a curve makes of (level * sine): the constant part and the part at the pitch of the sine.
struct Table {
    static const int kPer = 64, kSize = 640;      // steps per doubling of (1 + level)
    float dc[kSize], fund[kSize]; int type = -1; double bias = 99;
    void build (int t, double b) {
        if (t == type && b == bias) return;
        type = t; bias = b; const int M = 96;
        for (int i = 0; i < kSize; i++) {
            const double lev = std::exp2 ((double)i / kPer) - 1; double sum = 0, sin1 = 0;
            for (int k = 0; k < M; k++) { const double s = std::sin (kPi * ((k + 0.5) / M - 0.5)), y = curve (t, lev * (s + b)); sum += y; sin1 += y * s; }
            dc[i] = (float)(sum / M); fund[i] = (float)(2 * sin1 / M);
        }
    }
    void get (double lev, double& d, double& f) const {
        double x = std::log2 (1 + lev) * kPer; if (x > kSize - 2) x = kSize - 2;
        const int i = (int)x; const double r = x - i; d = dc[i] + (dc[i + 1] - dc[i]) * r; f = fund[i] + (fund[i + 1] - fund[i]) * r;
    }
};

// ================================================================== the instrument
class Engine {
public:
    double p[kNumParams];
    // for displays: resonator length, level of the sine that is played, overtone level, pitch now (Hz)
    double seenBody = 0, seenSine = 0, seenDirt = 0, seenHz = 0;

    Engine () { for (int i = 0; i < kNumParams; i++) p[i] = kDefs[i].def; setSampleRate (48000); }
    void setSampleRate (double s) {
        sr = s > 1000 ? s : 48000;
        // low-pass for going from 4 x the sample rate back to 1 x: windowed sinc
        double sum = 0; for (int i = 0; i < kTaps; i++) { const double t = i - (kTaps - 1) / 2.0, x = 2 * 0.1125 * t, w = 0.42 + 0.5 * std::cos (2 * kPi * t / kTaps) + 0.08 * std::cos (4 * kPi * t / kTaps); fir[i] = (t == 0 ? 1 : std::sin (kPi * x) / (kPi * x)) * w; sum += fir[i]; }
        for (double& f : fir) f /= sum;
        reset ();
    }
    void reset () {
        a = 0; wetFade = 1; c = 1; s = 0; ghost = 0; stage = IDLE; held = 0; nq = 0; pulseLeft = 0; clickEnv = clickLp = 0; std::memset (hist, 0, sizeof hist); hp = 0; ic1 = ic2 = 0; lim = 0; logHz = target = 5; relTop = 1; age = 1e9; first = true;
    }
    void noteOn (int note, double vel, int at) { push (note, vel, at); }
    void noteOff (int note, int at) { push (note, 0, at); }

    // Render n samples of mono output.
    // clean, if given, receives the sine alone.
    void process (float* out, int n, float* clean = nullptr) {
        const int type = (int)p[pType];
        table.build (type, p[pBias] / 100 * 0.7);
        const double sm = first ? 1 : 1 - std::exp (-1 / (0.01 * sr)); first = false;
        const double tDrive = std::pow (10.0, driveDb (type) * p[pDrive] / 100 / 20), tDirt = p[pDirt] / 100 * std::min (1.0, p[pDrive] / 6), tSq = p[pSquash] / 100, tVol = std::pow (10.0, p[pVolume] / 20), tLock = p[pLock] > 0.5 ? 1 : 0;
        const double tEdge = std::tan (kPi * std::min (p[pEdge], sr * 0.45) / sr), tRes = 1.4 * std::pow (0.09, p[pBite] / 100);
        const double glide = p[pGlide] < 1 ? 1 : 1 - std::exp (-1 / (p[pGlide] / 1000 / 3 * sr));
        const double decay = std::exp (-6.908 / (p[pDecay] * sr)), release = std::exp (-6.908 / (p[pRelease] * sr)), ghostFall = std::exp (-1 / (0.0015 * sr)), ghostFade = 1 - ghostFall;
        const double clickFall = std::exp (-1 / (0.0004 * sr)), clickCoef = 1 - std::exp (-2 * kPi * p[pClickTone] / sr), limRel = std::exp (-1 / (0.12 * sr));
        const bool oneShot = p[pGate] > 0.5; const double sus = oneShot ? 0 : p[pSustain] / 100, tune = p[pTune] / 12, punchT = p[pPunchTime] / 1000;
        for (int i = 0; i < n; i++) {
            for (int k = 0; k < nq;) if (q[k].at <= i) { const Ev e = q[k]; for (int j = k; j + 1 < nq; j++) q[j] = q[j + 1]; nq--; play (e, oneShot); } else k++;
            drive += (tDrive - drive) * sm; dirt += (tDirt - dirt) * sm; squash += (tSq - squash) * sm; vol += (tVol - vol) * sm; lock += (tLock - lock) * sm; edge += (tEdge - edge) * sm; res += (tRes - res) * sm;

            // ---- pitch: glide, then the punch (held, then a quick fall) and the sigh
            logHz += (target - logHz) * glide;
            double bend = tune; const double t = age / sr; age += 1;
            if (punch > 0) { const double e = t < punchT ? 1 : std::exp (-(t - punchT) / (0.35 * punchT)); bend += punch / 12 * e; }
            if (p[pSigh] > 0) bend += p[pSigh] / 12 * std::exp (-t / 0.25);
            const double hz = std::min (sr * 0.2, std::exp2 (logHz + bend)), w = 2 * kPi * hz / sr;

            // ---- length of the vector: hit, attack, decay to sustain, release
            if (pulseLeft > 0) {        // the 1 ms trigger pulse pushes the resonator
                const double u = pulseGain * std::sin (kPi * (pulseLen - pulseLeft + 0.5) / pulseLen); pulseLeft--;
                const double x = a * c + u, y = a * s; a = std::sqrt (x * x + y * y); if (a > 1e-12) { c = x / a; s = y / a; }
                if (pulseLeft == 0) stage = FALL;
            } else if (stage == RISE) { a += rise; if (a >= level) { a = level; stage = FALL; } }
            else if (stage == FALL) { const double to = sus * level; a = a > to ? to + (a - to) * decay : a; }
            else if (stage == LET) { a *= release; if (a < 1e-5) { a = 0; stage = IDLE; } }
            const double letGo = stage == LET && relTop > 0 ? std::min (1.0, a / relTop) : 1;

            // the overtones follow a release; when a new note starts during one they come back within a ms
            wetFade = letGo < wetFade ? letGo : wetFade + (letGo - wetFade) * ghostFade;

            // ---- the click: the pulse leaking to the output through a low-pass
            clickEnv *= clickFall; clickLp += (clickEnv - clickLp) * clickCoef; const double click = clickLp;

            // ---- what the distortion does to the sine at this level
            double dc, fu, gdc = 0, gfu = 0; const double lev = drive * a, off = lev * table.bias; table.get (lev, dc, fu);
            ghost *= ghostFall; if (ghost < 1e-6) ghost = 0; const double glev = drive * ghost; if (ghost > 0) table.get (glev, gdc, gfu);
            // the sine that is heard: never softer than the clean one; Squash lifts it as a distortion would
            const double body = a + squash * std::max (0.0, fu * letGo - a), old = ghost + squash * std::max (0.0, gfu - ghost) * std::min (1.0, ghost * 20);
            const double keep = 1 - (1 - lock) * std::min (1.0, dirt);
            double sine = (body * s + old * gs) * keep;

            // ---- overtones, at four times the sample rate
            double wet = 0;
            const double qc = std::cos (w / 4), qs = std::sin (w / 4), gc4 = ghostC, gs4 = ghostS;
            for (int k = 0; k < 4; k++) {
                double d = 0;
                if (dirt > 1e-5) { d = curve (type, drive * (a * s + ghost * gs + 0.7 * click) + off + glev * table.bias) - dc - gdc - (fu * s + gfu * gs) * lock; d *= wetFade; }
                hist[hp] = hist[hp + kTaps] = d; if (++hp == kTaps) hp = 0;
                const double nc = c * qc - s * qs; s = c * qs + s * qc; c = nc;
                if (ghost > 0) { const double ng = gc * gc4 - gs * gs4; gs = gc * gs4 + gs * gc4; gc = ng; }
            }
            const double fix = 1.5 - 0.5 * (c * c + s * s); c *= fix; s *= fix;       // keep the direction at length 1
            if (dirt > 1e-5) for (int k = 0; k < kTaps; k++) wet += hist[hp + k] * fir[k];
            // Edge and Bite: resonant low-pass on the overtones only
            { const double g = edge, den = 1 / (1 + g * (g + res)), v3 = wet - ic2, v1 = den * (ic1 + g * v3), v2 = ic2 + g * v1; ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2; wet = v2; }
            wet *= dirt;

            double y = (sine + wet + click * 0.8) * vol;
            // safety limiter at -0.5 dBFS
            lim = std::max (std::fabs (y), lim * limRel); if (lim > 0.944) y *= 0.944 / lim;
            out[i] = (float)y; if (clean) clean[i] = (float)(sine * vol);
            seenBody = a; seenSine = body * keep; seenDirt += (wet * wet - seenDirt) * 0.0005; seenHz = hz;
        }
        for (int k = 0; k < nq; k++) q[k].at -= n;
    }

private:
    enum Stage { IDLE, RISE, FALL, LET };
    struct Ev { int note; double vel; int at; };
    void push (int note, double vel, int at) { if (nq < 32) q[nq++] = {note, vel, std::max (0, at)}; }
    static double hzOf (int note) { return std::log2 (440.0) + (note - 69) / 12.0; }

    // Last key wins. A note that overlaps the one before it slides there without a new hit, as long as
    // there is still something ringing.
    void play (const Ev& e, bool oneShot) {
        const bool any = held > 0; int w = 0;
        for (int k = 0; k < held; k++) if (keys[k] != e.note) keys[w++] = keys[k];
        const bool was = w != held; held = w;
        if (e.vel <= 0) {
            if (!was) return;
            if (held > 0) { target = hzOf (keys[held - 1]); return; }
            if (!oneShot && stage != IDLE) { stage = LET; relTop = a; pulseLeft = 0; }
            return;
        }
        if (held == 16) { for (int k = 1; k < 16; k++) keys[k - 1] = keys[k]; held--; }
        keys[held++] = e.note; target = hzOf (e.note);
        if (any && a > 0.02 && stage != LET) return;      // slide
        logHz = target; hit (e.vel);
    }
    void hit (double vel) {
        level = 1 - (1 - vel) * p[pVelLevel] / 100; const double vp = 1 - (1 - vel) * p[pVelPunch] / 100;
        punch = p[pPunch] * vp; age = 0; clickEnv += p[pClick] / 100 * vp * 2;
        if (p[pRetrig] < 0.5) {     // Clean: the old note fades within a few ms, the new one starts from zero
            if (a > ghost) { ghost = a; gc = c; gs = s; const double w = 2 * kPi * seenHz / sr / 4; ghostC = std::cos (w); ghostS = std::sin (w); }
            a = 0; c = 1; s = 0;
        }                           // Analog: the new pulse adds to what still rings, so every hit differs a little
        if (p[pAttack] < 1) {
            const double hz = std::min (sr * 0.2, std::exp2 (logHz + p[pTune] / 12 + (punch + p[pSigh]) / 12)), w = 2 * kPi * hz / sr;
            pulseLen = std::max (2, (int)(std::min (0.001, 0.1 / hz) * sr)); double x = 0, y = 0;
            for (int k = 0; k < pulseLen; k++) { const double u = std::sin (kPi * (k + 0.5) / pulseLen), nx = (x + u) * std::cos (w) - y * std::sin (w); y = (x + u) * std::sin (w) + y * std::cos (w); x = nx; }
            pulseGain = level / std::sqrt (x * x + y * y); pulseLeft = pulseLen; stage = RISE;
        } else { stage = RISE; rise = level / (p[pAttack] / 1000 * sr); pulseLeft = 0; }
    }

    static const int kTaps = 96;
    double sr = 48000, a = 0, wetFade = 1, c = 1, s = 0, ghost = 0, gc = 1, gs = 0, ghostC = 1, ghostS = 0, level = 1, rise = 0, relTop = 1, punch = 0, age = 1e9, logHz = 5, target = 5;
    double pulseGain = 0, clickEnv = 0, clickLp = 0, drive = 1, dirt = 0, squash = 0, vol = 0.5, lock = 1, edge = 0.3, res = 1.4, ic1 = 0, ic2 = 0, lim = 0;
    int pulseLen = 48, pulseLeft = 0, held = 0, nq = 0, hp = 0; int keys[16] = {}; Ev q[32]; Stage stage = IDLE; bool first = true;
    double fir[kTaps], hist[2 * kTaps] = {}; Table table;
};
} // namespace diep
