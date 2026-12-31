// GerommelFX - the rumble of Gerommel for a kick that is already there (header only)
//
// gerommel_engine.h has two parts: Kick makes a kick drum, Rumble makes the rumble out of any kick. This file
// uses only Rumble, unchanged, and puts the incoming sound where the built-in kick was. Three things are new:
//   Gain     how loud the kick goes into the rumble (more = more drive); what you hear of the kick stays the same
//   Listen   a low-pass in front of the rumble, so that in a drum loop it follows the kick and not the hats
//   Bypass   fades to the untouched input
#pragma once
#include "gerommel_engine.h"

namespace gerommel {
enum FxId { xGain = pPitch, xListen, xBypass, kNumFx };      // ids 0 to 23 are those of the engine: its first three pages
static const Def kFxDefs[3] = { {"Gain", -24, 24, 0, "dB", LIN}, {"Listen", 60, 20000, 20000, "Hz", LOG}, {"Bypass", 0, 1, 0, "Off|On", LIST} };
// Volume starts at +1.9 dB. With Kick at 80 % the kick then comes out as loud as it went in.
static const double kFxVolume = 1.94;
inline const Def& fxDef (int id) { return id < xGain ? kDefs[id] : kFxDefs[id - xGain]; }
inline double fxPlain (int id, double n) { if (id < xGain) return toPlain (id, n); const Def& d = fxDef (id); n = std::min (1.0, std::max (0.0, n)); return d.curve == LIST ? std::floor (n + .5) : d.curve == LOG ? d.lo * std::pow (d.hi / d.lo, n) : d.lo + (d.hi - d.lo) * n; }
inline double fxNorm (int id, double v) { if (id < xGain) return toNorm (id, v); const Def& d = fxDef (id); return d.curve == LOG ? std::log (v / d.lo) / std::log (d.hi / d.lo) : (v - d.lo) / (d.hi - d.lo); }
inline bool fxInPreset (int id) { return id < xGain && inPreset (id); }

class FxPlayer {
public:
    double p[kNumParams], gain = 0, listen = 20000, bypass = 0; Rumble rumble;
    FxPlayer () { for (int i = 0; i < kNumParams; i++) p[i] = kDefs[i].def; p[pVolume] = kFxVolume; }
    void set (int id, double v) { if (id < xGain) p[id] = v; else (id == xGain ? gain : id == xListen ? listen : bypass) = v; }
    void setSampleRate (double r) { sr = r > 1000 ? std::min (r, 192000.0) : 48000; rumble.setSampleRate (sr); lp[0].clear (); lp[1].clear (); first = true; }      // allocates memory: not on the audio thread
    // Input and output may be the same memory.
    void process (const float* iL, const float* iR, float* L, float* R, int frames, bool playing, double ppq, double tempo) {
        if (!(tempo >= 20 && tempo <= 400)) tempo = 120;
        const double beat = 60 / tempo * sr, per = 1 / beat, s = 1 / (.01 * sr); const bool follow = !playing || p[pDuckBy] > .5;
        const double tKick = p[pKick] * .01, tRum = std::pow (p[pRumble] * .01, 1.5), tVol = p[pVolume] <= -39.9 ? 0 : std::pow (10., p[pVolume] / 20), tGain = std::pow (10., gain / 20), tOff = bypass > .5, tOpen = listen > 19900;
        lp[0].set (std::min (listen, sr * .4), .541, sr); lp[1].set (std::min (listen, sr * .4), 1.307, sr);      // together a 24 dB low-pass
        if (first) { kickG = tKick; rumG = tRum; vol = tVol; in = tGain; off = tOff; open = tOpen; first = false; }
        for (int i = 0; i < frames; i++) {
            // a broken sample from another plug-in must not stay in the echo for ever
            double a = iL ? iL[i] : 0, b = iR ? iR[i] : 0; if (!(std::fabs (a) < 100)) a = 0; if (!(std::fabs (b) < 100)) b = 0;
            kickG += s * (tKick - kickG); rumG += s * (tRum - rumG); vol += s * (tVol - vol); in += s * (tGain - in); off += s * (tOff - off); open += s * (tOpen - open);
            const double x = (a + b) * .5 * in, y = lp[1].low (lp[0].low (x)), at = ppq + i * per, phase = playing ? std::max (0.0, at - std::floor (at + 1e-6)) : 0;
            double l, r; rumble.next (tOpen && open > .9999 ? x : y + (x - y) * open, phase, beat, follow, false, true, p, l, r);
            // the same mix and soft limit as in the instrument
            const double wl = Engine::soft ((a * kickG + l * rumG) * vol), wr = Engine::soft ((b * kickG + r * rumG) * vol);
            if (off > .9999) { L[i] = iL ? iL[i] : 0; R[i] = iR ? iR[i] : 0; } else { L[i] = (float)(wl + (a - wl) * off); R[i] = (float)(wr + (b - wr) * off); }
        }
    }
private:
    Svf lp[2]; double sr = 48000, kickG = 0, rumG = 0, vol = 0, in = 1, off = 0, open = 1; bool first = true;
};
} // namespace gerommel
