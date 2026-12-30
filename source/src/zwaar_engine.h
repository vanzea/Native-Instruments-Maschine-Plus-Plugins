// Zwaar - monophonic bass synthesizer engine (header only, no dependencies)
//
// One sound only: a fat, heavy, overdriven bass in the manner of Lorn's productions. Unlike
// Slagwerk, Lood and Storing it does not generate patterns: it is played with MIDI notes.
//
// SIGNAL PATH (version 1.1)
//
//   three detuned saws ("reese") --+
//   sine one octave up, +18 cents -+-> resonant low-pass (Growl, Bite, follows the keyboard)
//        --> asymmetric overdrive --> wave folder (Dirt) --> noise (Noise) --> crusher (Crush)
//        --> low-pass (Tone) --> a third, gentle saturation --> high-pass at 70 Hz
//        --> small dark room (Space) ---------------------------------------------+
//                                                                                 +--> soft limiter
//   sine at the note's pitch, lightly saturated ("sub", Weight) ------------------+    --> low-pass, 24 dB/oct (LowPass) --> out
//   optional sine one octave below the note (SubOct) -----------------------------+
//
// The idea behind the two branches: detuned oscillators beat against each other, and after heavy
// distortion that beating makes the lowest octave swell and vanish. So the distorted branch is
// high-passed and the low end comes from a separate, steady sine that is never distorted hard.
// That gives rough edges and a solid bottom at the same time.
//
// Version 1.1 follows a published walk-through of this kind of bass more closely. From it come:
//   - the extra sine an octave up, tuned 18 cents sharp: it beats slowly against the second
//     harmonic of everything else, which makes the tone throb without any modulation
//   - movement in PITCH: the whole sound, sub included, drifts a few cents up and down (there
//     done with a chorus, here with slow oscillators, see Motion)
//   - movement in SATURATION: the level going into the distortion drifts and follows velocity,
//     so the amount of harmonics keeps changing
//   - a dark signal into several mild distortion stages in a row, not one extreme one
//   - a little noise ground into the sound, and a small room around it
//   - a slowish attack and a slower release by default
//
// The distorted branch is stereo (the two outer saws lean left and right, Width); the sub is mono.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>

namespace zwaar {

// Everything the knobs control, as plain values (0..1 unless noted).
struct Params {
    float weight = 0.8f;      // level of the clean sub sine
    float dirt = 0.6f;        // overdrive and folding amount
    float growl = 0.45f;      // cutoff of the filter in front of the distortion
    float bite = 0.5f;        // how far each new note opens that filter
    float detune = 0.45f;     // spread of the three saws
    float motion = 0.35f;     // slow drift of detune, filter and pitch
    float glide = 0.35f;      // portamento time between notes
    float volume = 0.7f;
    float attack = 0.3f;      // amplitude attack time (default about 45 ms: the notes swell in)
    float release = 0.45f;    // amplitude release time (default about 0.4 s)
    float decay = 0.45f;      // how fast the filter closes again after a note starts
    float reso = 0.35f;       // resonance of the filter
    float tone = 0.5f;        // low-pass after the distortion: dull <-> fizzy
    float width = 0.3f;       // stereo spread of the distorted branch
    float crush = 0.0f;       // sample-rate reduction of the distorted branch
    int   octave = 0;         // transposition in octaves, -2..+1
    float upper = 0.5f;       // level of the sine an octave up, tuned 18 cents sharp
    float noise = 0.15f;      // noise ground into the distorted branch
    float space = 0.2f;       // small dark room on the distorted branch
    float lowpass = 1.0f;     // final low-pass on the whole sound: 1 = fully open (bypassed), lower = darker
    float subOct = 0.0f;      // level of a second clean sine, one octave below the note
};

static inline float clamp01 (float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }

// State variable filter (topology preserving form): low-pass, band-pass and high-pass at once.
// fc = cutoff in Hz, q = resonance (0.707 = flat).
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

// Small dark room: four feedback delay lines with damping (the same design as Lood's reverb).
// The four delay lengths are prime numbers (at 44.1 kHz) so their echoes do not pile up; each line
// is low-pass filtered, which makes the tail dark; the feedback subtracts half the sum of all lines
// from each one (a Householder reflection), which keeps the energy from building up.
struct Reverb {
    static const int kMax = 8192;
    float buf[4][kMax]; int len[4] = {1499, 1913, 2281, 2687}; int pos = 0; float lp[4] = {0, 0, 0, 0};
    float fb = 0.7f, damp = 0.25f;
    Reverb () { clear (); }
    void clear () { memset (buf, 0, sizeof (buf)); lp[0] = lp[1] = lp[2] = lp[3] = 0.f; }
    void setup (float sr, float space) {
        static const int base[4] = {1499, 1913, 2281, 2687};
        for (int i = 0; i < 4; i++) len[i] = std::min (kMax - 1, (int)(base[i] * sr / 44100.f));
        fb = 0.55f + 0.3f * space; damp = 0.22f;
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

// Sawtooth oscillator with polyBLEP: a naive saw jumps from +1 to -1 in one sample, which creates
// aliasing (false, inharmonic tones). PolyBLEP smooths the two samples around the jump with a
// small polynomial, which removes most of it at almost no cost.
struct Saw {
    float ph = 0.f;
    inline float tick (float inc) {            // inc = frequency / sample rate
        ph += inc; if (ph >= 1.f) ph -= 1.f;
        float y = 2.f * ph - 1.f;
        if (ph < inc) { float t = ph / inc; y -= t + t - t * t - 1.f; }                 // just after the jump
        else if (ph > 1.f - inc) { float t = (ph - 1.f) / inc; y -= t * t + t + t + 1.f; }   // just before it
        return y;
    }
};

class Engine {
public:
    Params p;
    double sr = 44100.0;

    // ---- note handling: monophonic, the last key pressed sounds; releasing it returns to the one before
    static const int kMaxHeld = 8;
    int held[kMaxHeld]; int nHeld = 0;
    float curVel = 0.8f;
    bool gate = false;

    // ---- queued MIDI events, so notes start on the exact sample
    struct Ev { int offset; int note; float vel; };   // vel > 0: note on, vel = 0: note off
    static const int kQ = 64;
    Ev q[kQ]; int qn = 0;

    // ---- voice state
    float freq = 55.f, target = 55.f;          // current (gliding) and wanted frequency in Hz
    Saw sawC, sawL, sawR;                       // centre saw and the two detuned ones
    float subPh = 0.f;
    float upPh = 0.f;                           // phase of the sine an octave up
    float lowPh = 0.f;                          // phase of the sine an octave down (SubOct)
    float sSubOct = 0.f;                        // smoothed SubOct knob
    uint32_t rngState = 0x2545F491u;            // noise generator (xorshift32)
    Reverb verb;
    bool verbStale = false;                     // true after a silence: the room still holds an old tail
    float env = 0.f;                            // amplitude envelope 0..1
    float fEnv = 0.f;                           // filter envelope 0..1, jumps to 1 on every new note
    float lfo1 = 0.f, lfo2 = 0.3f, lfo3 = 0.7f; // three slow, unrelated drift phases
    SVF preL, preR, postL, postR, hpL, hpR;
    SVF outL1, outL2, outR1, outR2;             // final low-pass: two 12 dB stages per channel = 24 dB/oct
    float sLowpass = 1.f;                       // smoothed LowPass knob, so turning it does not zip
    float crPh = 1.f, crL = 0.f, crR = 0.f;     // crusher: phase and held samples
    int ctl = 0;                                // counts samples between filter coefficient updates
    // smoothed copies of knobs that would click if they jumped
    float sWeight = 0.8f, sVol = 0.5f, sDirt = 0.6f;

    Engine () { memset (held, 0, sizeof (held)); }
    void setSampleRate (double s) { sr = s; hpL.set (70.f, 0.707f, (float)sr); hpR.set (70.f, 0.707f, (float)sr); }
    void reset () { qn = 0; nHeld = 0; gate = false; env = 0.f; fEnv = 0.f; }

    // Called by the plug-in wrapper for incoming MIDI. offset = sample position inside the next block.
    void noteOn (int note, float velocity, int offset) { if (qn < kQ) q[qn++] = {offset, note, std::max (0.01f, velocity)}; }
    void noteOff (int note, int offset) { if (qn < kQ) q[qn++] = {offset, note, 0.f}; }

    static inline float noteHz (int note) { return 440.f * std::pow (2.f, (note - 69) / 12.f); }

    void startNote (int note, float velocity) {
        // remove the note if it is already held, then put it on top of the stack
        for (int i = 0; i < nHeld; i++) if (held[i] == note) { for (int k = i; k < nHeld - 1; k++) held[k] = held[k + 1]; nHeld--; break; }
        if (nHeld == kMaxHeld) { for (int k = 0; k < kMaxHeld - 1; k++) held[k] = held[k + 1]; nHeld--; }
        held[nHeld++] = note;
        target = noteHz (note);
        if (env < 0.02f) freq = target;        // from silence: start on pitch; otherwise glide there
        if (verbStale) { verb.clear (); verbStale = false; }   // do not let an old tail burst out with the new note
        curVel = velocity; gate = true; fEnv = 1.f;
    }
    void stopNote (int note) {
        for (int i = 0; i < nHeld; i++) if (held[i] == note) { for (int k = i; k < nHeld - 1; k++) held[k] = held[k + 1]; nHeld--; break; }
        if (nHeld > 0) target = noteHz (held[nHeld - 1]);   // fall back to the key still held (legato)
        else gate = false;
    }

    // Render n samples.
    void process (float* outL, float* outR, int n) {
        const float fs = (float)sr, dt = 1.f / fs, twoPi = 6.2831853f;
        // ---- per-block constants derived from the knobs
        const float octMul = std::pow (2.f, (float)p.octave);
        const float glideK = 1.f - std::exp (-1.f / ((0.002f + 0.5f * p.glide * p.glide) * fs));      // 2 ms .. 0.5 s
        const float atkK = 1.f - std::exp (-1.f / ((0.001f + 0.5f * p.attack * p.attack) * fs));      // 1 ms .. 0.5 s
        const float relK = std::exp (-1.f / ((0.005f + 2.f * p.release * p.release) * fs));           // 5 ms .. 2 s
        const float fEnvK = std::exp (-1.f / ((0.03f + 1.2f * p.decay * p.decay) * fs));              // 30 ms .. 1.2 s
        const float detCents = 4.f + 40.f * p.detune;                                                   // 4 .. 44 cents each way
        const float res = 0.7f + 3.5f * p.reso;
        const float baseCut = 70.f * std::pow (2.f, p.growl * 6.f);                                     // 70 Hz .. 4.5 kHz
        const float postCut = 700.f * std::pow (2.f, p.tone * 3.7f);                                    // 700 Hz .. 9 kHz
        const float crRate = 1.f / (1.f + p.crush * p.crush * 30.f * (fs / 44100.f));                   // crusher clock
        const float wL = 0.5f + 0.5f * p.width, wR = 0.5f - 0.5f * p.width;                             // where the outer saws sit
        // Volume: 70 % gives the same level as the other three plug-ins; 100 % ends just below full scale
        const float volGain = 0.686f * std::pow (p.volume / 0.7f, 1.05f);
        postL.set (postCut, 0.707f, fs); postR.set (postCut, 0.707f, fs);
        verb.setup (fs, p.space);
        // Final low-pass (LowPass knob). The knob maps exponentially from 40 Hz to about 20 kHz, so equal
        // turns are equal musical intervals (9 octaves over the knob's travel). The two stages use the
        // Q values of a 4th-order Butterworth filter (0.541 and 1.307): flat up to the cutoff, no peak.
        // Above 99.5 % the filter is skipped entirely, so the default leaves the sound untouched.
        sLowpass += (clamp01 (p.lowpass) - sLowpass) * 0.25f;          // smoothed once per block
        const bool lpOn = sLowpass < 0.995f;
        if (lpOn) {
            const float fc = 40.f * std::pow (2.f, sLowpass * 9.f);
            outL1.set (fc, 0.541f, fs); outL2.set (fc, 1.307f, fs); outR1.set (fc, 0.541f, fs); outR2.set (fc, 1.307f, fs);
        }
        const float wet = p.space * p.space * 1.6f;
        const float upRatio = 2.f * std::pow (2.f, 18.f / 1200.f);                                      // one octave plus 18 cents

        for (int i = 0; i < n; i++) {
            // ---- MIDI events due on this sample
            for (int k = 0; k < qn;) {
                if (q[k].offset <= 0) { if (q[k].vel > 0.f) startNote (q[k].note, q[k].vel); else stopNote (q[k].note); q[k] = q[--qn]; }
                else { q[k].offset--; k++; }
            }
            // ---- envelopes and smoothing
            if (gate) env += (1.f - env) * atkK; else env *= relK;
            fEnv *= fEnvK;
            sWeight += (p.weight - sWeight) * 0.002f; sVol += (volGain - sVol) * 0.002f; sDirt += (p.dirt - sDirt) * 0.002f;
            if (env < 0.0003f && !gate) {       // silent: skip the work, but keep filters from ringing on stale state
                outL[i] = outR[i] = 0.f; env = 0.f; verbStale = true; continue;
            }
            // ---- slow drift (Motion): three sines at unrelated rates, like an unstable tape machine
            lfo1 += 0.23f * dt; if (lfo1 >= 1.f) lfo1 -= 1.f;
            lfo2 += 0.37f * dt; if (lfo2 >= 1.f) lfo2 -= 1.f;
            lfo3 += 0.11f * dt; if (lfo3 >= 1.f) lfo3 -= 1.f;
            const float m1 = std::sin (twoPi * lfo1), m2 = std::sin (twoPi * lfo2), m3 = std::sin (twoPi * lfo3);
            // ---- pitch: glide toward the target, then let the whole sound (sub included) drift.
            //      Two unrelated slow sines give an irregular wander of up to about +-14 cents at full Motion.
            freq += (target - freq) * glideK;
            const float f = freq * octMul * (1.f + p.motion * (0.005f * m3 + 0.003f * m2));
            const float det = std::pow (2.f, detCents * (1.f + 0.5f * p.motion * m1) / 1200.f);   // detune as a frequency ratio
            // ---- oscillators
            const float c = sawC.tick (f * dt), a = sawL.tick (f * det * dt), b = sawR.tick (f / det * dt);
            upPh += f * upRatio * dt; if (upPh >= 1.f) upPh -= 1.f;
            const float up = std::sin (twoPi * upPh) * p.upper * 0.8f;   // slightly sharp octave: beats against the saws' second harmonic
            float xl = (c * 0.6f + a * wL + b * wR) * 0.5f + up;
            float xr = (c * 0.6f + a * wR + b * wL) * 0.5f + up;
            subPh += f * dt; if (subPh >= 1.f) subPh -= 1.f;
            float sub = std::tanh (std::sin (twoPi * subPh) * 1.6f) * 0.9f;         // sine with slightly squared-off shoulders
            // ---- SubOct: a second clean sine one octave below the note. Below about 20 Hz a tone is no
            //      longer heard and only eats headroom, so it fades out as its pitch falls from 28 to 20 Hz
            //      (that is: for played notes below roughly A0 = 55 Hz down to E0 = 41 Hz).
            sSubOct += (p.subOct - sSubOct) * 0.002f;
            float subOctOut = 0.f;
            if (sSubOct > 0.0005f) {
                lowPh += 0.5f * f * dt; if (lowPh >= 1.f) lowPh -= 1.f;
                const float fade = clamp01 ((0.5f * f - 20.f) / 8.f);
                subOctOut = std::sin (twoPi * lowPh) * sSubOct * fade * 0.8f;
            }
            // ---- filter in front of the distortion; its coefficients are refreshed every 16 samples
            if ((ctl++ & 15) == 0) {
                float cut = baseCut * (1.f + p.bite * fEnv * 8.f * (0.5f + 0.5f * curVel)) * (1.f + 0.35f * p.motion * m2);
                cut *= std::sqrt (std::max (0.25f, f / 55.f));  // key tracking: higher notes open the filter a little more
                cut = std::max (cut, f * 1.2f);                 // never close below the note itself
                preL.set (cut, res, fs); preR.set (cut, res, fs);
            }
            float lp, bp, hp;
            preL.tick (xl, lp, bp, hp); xl = lp;
            preR.tick (xr, lp, bp, hp); xr = lp;
            // ---- overdrive: a biased tanh clips the two half-waves differently, which adds even
            //      harmonics (the "growl"); subtracting tanh(bias) removes the offset this creates
            //      The gain going in is not constant: it follows velocity and drifts with Motion, so the
            //      amount of harmonics keeps moving (movement in saturation, next to the movement in pitch).
            const float pre = (1.5f + sDirt * sDirt * 38.f) * (0.65f + 0.7f * curVel) * (1.f + 0.5f * p.motion * m1);
            xl = std::tanh (xl * pre + 0.35f) - 0.3364f;        // tanh(0.35) = 0.3364
            xr = std::tanh (xr * pre + 0.35f) - 0.3364f;
            // ---- wave folder: past a certain level the wave is bent back instead of flattened,
            //      which adds the harsh upper edge; blended in with Dirt
            const float fold = 1.5708f * (1.f + 2.2f * sDirt), fmix = 0.65f * sDirt;
            xl += (std::sin (xl * fold) - xl) * fmix;
            xr += (std::sin (xr * fold) - xr) * fmix;
            // ---- noise: follows the level of the signal, so it sits on the sound instead of beside it
            if (p.noise > 0.001f) {
                const float ng = p.noise * 0.35f;
                xl += whiteNoise () * ng * (0.25f + std::fabs (xl));
                xr += whiteNoise () * ng * (0.25f + std::fabs (xr));
            }
            // ---- crusher: hold each sample for several ticks (off when Crush is 0)
            if (p.crush > 0.001f) {
                crPh += crRate;
                if (crPh >= 1.f) { crPh -= 1.f; crL = xl; crR = xr; }
                xl = crL; xr = crR;
            }
            // ---- tame the fizz, then remove everything below 70 Hz (the sub takes over there)
            //      Between the two filters sits the third, gentle saturation stage.
            postL.tick (xl, lp, bp, hp); hpL.tick (std::tanh (lp * 1.3f) * 0.9f, lp, bp, hp); xl = hp;
            postR.tick (xr, lp, bp, hp); hpR.tick (std::tanh (lp * 1.3f) * 0.9f, lp, bp, hp); xr = hp;
            // ---- room: a short dark reverb on the distorted branch only (the sub stays dry)
            if (wet > 0.0005f) { float wl, wr; verb.tick ((xl + xr) * 0.5f, wl, wr); xl += wl * wet; xr += wr * wet; }
            // ---- mix the two branches, apply the envelope and velocity
            const float amp = env * (0.55f + 0.45f * curVel);
            float l = (xl * 1.1f + sub * sWeight * 0.7f + subOctOut) * amp;
            float r = (xr * 1.1f + sub * sWeight * 0.7f + subOctOut) * amp;
            // ---- soft limiter: transparent below 0.7, rounds off what goes above
            l = limit (l); r = limit (r);
            // ---- final low-pass on everything, after the limiter so nothing can add highs behind it
            if (lpOn) {
                outL1.tick (l, lp, bp, hp); outL2.tick (lp, lp, bp, hp); l = lp;
                outR1.tick (r, lp, bp, hp); outR2.tick (lp, lp, bp, hp); r = lp;
            }
            l *= sVol; r *= sVol;
            outL[i] = l + 1e-20f; outR[i] = r + 1e-20f;   // the tiny offset keeps the filters out of denormal numbers
        }
    }
    // White noise in -1..1 (xorshift32).
    inline float whiteNoise () { rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5; return (rngState >> 8) * (2.0f / 16777216.0f) - 1.f; }
    static inline float limit (float x) {
        float a = std::fabs (x);
        if (a < 0.7f) return x;
        float y = 0.7f + 0.3f * std::tanh ((a - 0.7f) / 0.3f);
        return x < 0.f ? -y : y;
    }
};

} // namespace zwaar
