// Gloed - dub chord synthesizer (header only)
//
// WHAT IT IS
// A stab machine: one key plays a whole chord, which runs through drive, a resonant filter, a tape echo,
// a plate, a slow wash, a pump and some dirt. It can play its own pattern, from one to eight bars long.
//
// WHERE IT COMES FROM
// The idea is that of the plug-in Radiance and its Enforcement dub chain by Vartio, which Jeroen's browser
// page "Radiance" is a port of. Those may not be copied or passed on (all rights reserved), so none of
// their code is used here: every sound-making part below was written for Gloed or comes from Kelder, on
// textbook methods (polyBLEP oscillators, a trapezoidal state-variable filter, feedback delay networks).
// Gloed therefore does the same job but doesn't sound exactly the same. The pattern generator and the first
// five patches were made for the page itself, and are taken from it.
//
// HOW IT IS BUILT
//   Pattern   which steps play, and how loud
//   Voice     one key: up to four chord notes of three oscillators and a sub each
//   Tape, Room, Dirt     echo, reverb (used twice: plate and wash), hiss and crackle
//   Engine    clock, voices, filter, the chain, the output
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace gloed {
static const double kPi = 3.14159265358979323846;

// ================================================================== parameters, eight per page
enum Id {
    pPatch, pPattern, pRoot, pCutoff, pReso, pDecay, pFeedback, pVolume,            // 1 main
    pRhythm, pLength, pHits, pSync, pVary, pEvolve, pGate, pSeed,                   // 2 pattern
    pChord, pInvert, pBlend, pDetune, pSub, pAttack, pSustain, pRelease,            // 3 voice
    pFilter, pDrive, pEnvAmt, pEnvDec, pLfoRate, pLfoDepth, pLfoShape, pSwing,      // 4 filter and movement
    pTime, pFree, pSend, pEchoTone, pEchoLow, pEchoDrive, pWow, pCross,             // 5 echo
    pPlate, pSize, pDamp, pWash, pWashDec, pWetLow, pPump, pPumpShape,              // 6 space
    pHiss, pCrackle, pLevel, pDry, pWidth, pLearn, pClear, pClock,               // 7 dirt and tools
    kNumParams };
enum Curve { LIN, LOG, INT, LIST };
struct Def { const char* name; double lo, hi, def; const char* unit; Curve curve; };
static const Def kDefs[kNumParams] = {
    {"Patch", 0, 19, 0, "", LIST}, {"Pattern", 0, 1, 1, "Off|On", LIST}, {"Root", 28, 64, 41, "note", INT}, {"Cutoff", 20, 20000, 340, "Hz", LOG},
    {"Resonance", 0, 100, 40, "%", LIN}, {"Decay", .05, 2, .22, "s", LOG}, {"Feedback", 0, 115, 74, "%", LIN}, {"Volume", -40, 6, -4, "dB", LIN},

    {"Rhythm", 0, 18, 1, "Generated|4 and 11|One|Off-beats|One late|Tresillo|Sixteenths|Two four|Answer|Rolling|3 and 11|3 11 15|7 and 15|3-3-2|Bubble|Between|Early turn|Every 3|Every 5", LIST}, {"Length", 0, 5, 0, "1 bar|2 bars|3 bars|4 bars|6 bars|8 bars", LIST},
    {"Hits", 0, 32, 0, "", INT}, {"Syncopate", 0, 100, 60, "%", LIN}, {"Variation", 0, 100, 0, "%", LIN}, {"Evolve", 0, 100, 0, "%", LIN}, {"Gate", .1, 8, .7, "steps", LOG}, {"Seed", 1, 99, 1, "", INT},

    {"Chord", 0, 9, 3, "Single|Minor|Minor 7|Minor 9|Sus4 add9|Fifth|Minor 11|Major 7|Sus2|Learned", LIST}, {"Inversion", 0, 3, 0, "", INT}, {"Blend", 0, 100, 20, "%", LIN}, {"Detune", 0, 40, 11, "ct", LIN},
    {"Sub", 0, 100, 30, "%", LIN}, {"Attack", .0005, .2, .002, "s", LOG}, {"Sustain", 0, 100, 8, "%", LIN}, {"Release", .02, 3, .18, "s", LOG},

    {"FilterType", 0, 2, 0, "Low-pass|Band-pass|High-pass", LIST}, {"Drive", 0, 24, 6, "dB", LIN}, {"EnvAmount", 0, 4, 2.3, "oct", LIN}, {"EnvDecay", .02, 1, .14, "s", LOG},
    {"LFO Rate", .01, 2, .06, "Hz2", LOG}, {"LFO Depth", 0, 3, 1.1, "oct", LIN}, {"LFO Shape", 0, 1, 0, "Sine|Drift", LIST}, {"Swing", 50, 75, 50, "%", LIN},

    {"EchoTime", 0, 11, 5, "1/16|1/8T|3/32|1/8|1/4T|3/16|1/4|1/2T|3/8|1/2|1/1|Free", LIST}, {"FreeTime", 20, 2000, 375, "ms", LOG}, {"Send", 0, 100, 62, "%", LIN}, {"EchoTone", 500, 12000, 1900, "Hz", LOG},
    {"EchoLow", 20, 500, 150, "Hz", LOG}, {"EchoDrive", 0, 100, 25, "%", LIN}, {"Wow", 0, 100, 32, "%", LIN}, {"Cross", 0, 100, 0, "%", LIN},

    {"Plate", 0, 100, 42, "%", LIN}, {"Size", 0, 100, 72, "%", LIN}, {"Damp", 0, 100, 50, "%", LIN}, {"Wash", 0, 100, 14, "%", LIN}, {"WashDecay", 0, 100, 60, "%", LIN},
    {"WetLow", 20, 500, 130, "Hz", LOG}, {"Pump", 0, 100, 0, "%", LIN}, {"PumpShape", 1, 4, 2, "x", LIN},

    {"Hiss", 0, 100, 30, "%", LIN}, {"Crackle", 0, 100, 25, "%", LIN}, {"Level", -24, 12, -2, "dB", LIN}, {"Dry", 0, 100, 100, "%", LIN}, {"Width", 0, 150, 100, "%", LIN},
    {"Learn", 0, 1, 0, "Off|Learn", LIST}, {"Clear", 0, 1, 0, "-|Clear", LIST}, {"Clock", 0, 1, 0, "Host|Free", LIST},
};
inline double toPlain (int id, double n) {
    const Def& d = kDefs[id]; n = std::min (1.0, std::max (0.0, n));
    if (d.curve == LIST || d.curve == INT) return d.lo + std::floor (n * (d.hi - d.lo) + .5);
    return d.curve == LOG ? d.lo * std::pow (d.hi / d.lo, n) : d.lo + (d.hi - d.lo) * n;
}
inline double toNorm (int id, double v) { const Def& d = kDefs[id]; return d.curve == LOG ? std::log (v / d.lo) / std::log (d.hi / d.lo) : (v - d.lo) / (d.hi - d.lo); }

// ================================================================== patches
// A patch is the defaults above (which are "Low stab") plus these changes. It leaves alone what belongs to
// your song: Pattern, Root, Volume, Clock, and the tools of page 7.
struct Change { int id; double v; };
struct Patch { const char* name; Change c[44]; };      // a list ends at {-1, 0}
static const int kNumPatches = 20;
static const Patch kPatches[kNumPatches] = {
    {"Low stab", {{-1, 0}}},
    {"Long weather", {{pLevel, 5}, {pRhythm, 2}, {pGate, 1.5}, {pChord, 2}, {pBlend, 35}, {pDetune, 16}, {pSub, 15}, {pAttack, .006}, {pDecay, .6}, {pSustain, 10}, {pRelease, .5}, {pDrive, 9}, {pFilter, 1}, {pCutoff, 520}, {pReso, 34}, {pEnvAmt, 1.4}, {pEnvDec, .3}, {pLfoRate, .09}, {pLfoDepth, 2}, {pLfoShape, 1}, {pTime, 8}, {pSend, 80}, {pFeedback, 95}, {pEchoTone, 1500}, {pEchoLow, 180}, {pEchoDrive, 40}, {pWow, 52}, {pPlate, 60}, {pSize, 88}, {pDamp, 65}, {pWash, 35}, {pWashDec, 80}, {pWetLow, 160}, {pHiss, 55}, {pCrackle, 45}, {-1, 0}}},
    {"Tight fifths", {{pLevel, -4}, {pRhythm, 6}, {pGate, .5}, {pChord, 5}, {pBlend, 75}, {pDetune, 6}, {pSub, 40}, {pDecay, .12}, {pSustain, 0}, {pRelease, .08}, {pDrive, 12}, {pCutoff, 260}, {pReso, 58}, {pEnvAmt, 3}, {pEnvDec, .09}, {pLfoDepth, 0}, {pTime, 2}, {pSend, 40}, {pFeedback, 60}, {pEchoTone, 2800}, {pEchoLow, 110}, {pWow, 14}, {pPlate, 20}, {pSize, 40}, {pWash, 0}, {pWetLow, 120}, {pPump, 35}, {pHiss, 20}, {pCrackle, 10}, {-1, 0}}},
    {"Breathing room", {{pLevel, 2}, {pRhythm, 4}, {pGate, 1}, {pChord, 4}, {pBlend, 10}, {pDetune, 13}, {pSub, 20}, {pAttack, .004}, {pDecay, .3}, {pSustain, 5}, {pRelease, .4}, {pDrive, 5}, {pCutoff, 600}, {pReso, 28}, {pEnvAmt, 1.7}, {pEnvDec, .2}, {pLfoRate, .04}, {pLfoDepth, 1.4}, {pTime, 4}, {pSend, 70}, {pFeedback, 82}, {pEchoTone, 2200}, {pEchoLow, 140}, {pWow, 38}, {pPlate, 50}, {pSize, 80}, {pWash, 40}, {pWashDec, 75}, {pWetLow, 140}, {pPump, 70}, {pPumpShape, 2.4}, {pHiss, 40}, {pCrackle, 30}, {-1, 0}}},
    {"Plain", {{pLevel, 5}, {pChord, 0}, {pBlend, 15}, {pDetune, 9}, {pSub, 25}, {pDecay, .35}, {pSustain, 25}, {pRelease, .25}, {pDrive, 0}, {pCutoff, 1200}, {pReso, 25}, {pEnvAmt, 0}, {pLfoDepth, 0}, {pTime, 6}, {pSend, 35}, {pFeedback, 55}, {pEchoTone, 2400}, {pEchoLow, 110}, {pWow, 17}, {pPlate, 25}, {pSize, 60}, {pWash, 0}, {pWetLow, 60}, {pHiss, 15}, {pCrackle, 10}, {-1, 0}}},
    // ---- made for the plug-in
    // so low and dark that the notes melt into one sound
    {"Under water", {{pLevel, -7}, {pRhythm, 4}, {pGate, 2}, {pChord, 6}, {pInvert, 0}, {pBlend, 0}, {pDetune, 18}, {pSub, 10}, {pAttack, .012}, {pDecay, .45}, {pSustain, 15}, {pRelease, .7}, {pCutoff, 170}, {pReso, 48}, {pEnvAmt, 1.6}, {pEnvDec, .35}, {pLfoShape, 1}, {pLfoDepth, .9}, {pTime, 5}, {pSend, 75}, {pFeedback, 86}, {pEchoTone, 1100}, {pWow, 60}, {pPlate, 55}, {pSize, 90}, {pDamp, 80}, {pWash, 30}, {pWashDec, 85}, {pWetLow, 90}, {pPump, 45}, {pHiss, 45}, {-1, 0}}},
    // short, thin and bright: the ticking chord over a heavy bass
    {"Tin roof", {{pLevel, 7}, {pRhythm, 3}, {pGate, .3}, {pChord, 3}, {pInvert, 2}, {pBlend, 60}, {pDetune, 5}, {pSub, 0}, {pDecay, .08}, {pSustain, 0}, {pRelease, .06}, {pDrive, 10}, {pFilter, 1}, {pCutoff, 1500}, {pReso, 45}, {pEnvAmt, 1.2}, {pEnvDec, .06}, {pLfoDepth, .6}, {pTime, 5}, {pSend, 50}, {pFeedback, 68}, {pEchoTone, 3800}, {pEchoLow, 320}, {pCross, 100}, {pPlate, 35}, {pSize, 45}, {pWash, 5}, {pWetLow, 260}, {-1, 0}}},
    // one stab per two bars, the echo does the rest, at the edge of running away
    {"Ghost ship", {{pLevel, 1}, {pRhythm, 2}, {pLength, 1}, {pVary, 100}, {pGate, 1}, {pChord, 3}, {pDetune, 14}, {pDecay, .3}, {pCutoff, 450}, {pEnvAmt, 2}, {pTime, 8}, {pSend, 90}, {pFeedback, 101}, {pEchoTone, 1700}, {pEchoLow, 210}, {pEchoDrive, 45}, {pWow, 70}, {pCross, 60}, {pPlate, 65}, {pSize, 92}, {pWash, 45}, {pWashDec, 90}, {pDry, 70}, {pHiss, 50}, {pCrackle, 50}, {-1, 0}}},
    // house organ stab with a dry middle
    {"Night bus", {{pLevel, -3}, {pRhythm, 5}, {pGate, 1.2}, {pChord, 2}, {pInvert, 1}, {pBlend, 90}, {pDetune, 4}, {pSub, 55}, {pDecay, .28}, {pSustain, 20}, {pRelease, .12}, {pDrive, 4}, {pCutoff, 700}, {pReso, 22}, {pEnvAmt, 1.3}, {pLfoDepth, .3}, {pTime, 3}, {pSend, 28}, {pFeedback, 45}, {pEchoTone, 3000}, {pPlate, 22}, {pSize, 45}, {pWash, 0}, {pSwing, 57}, {pHiss, 10}, {pCrackle, 10}, {-1, 0}}},
    // not a stab but a bed: slow, wide, moving by itself
    {"Glow", {{pLevel, -6}, {pRhythm, 2}, {pLength, 3}, {pGate, 8}, {pChord, 3}, {pInvert, 1}, {pBlend, 25}, {pDetune, 20}, {pSub, 20}, {pAttack, .15}, {pDecay, 1.8}, {pSustain, 55}, {pRelease, 2.6}, {pDrive, 3}, {pCutoff, 380}, {pReso, 36}, {pEnvAmt, .6}, {pEnvDec, .9}, {pLfoShape, 1}, {pLfoRate, .12}, {pLfoDepth, 1.7}, {pTime, 9}, {pSend, 55}, {pFeedback, 70}, {pPlate, 50}, {pSize, 95}, {pWash, 65}, {pWashDec, 95}, {pPump, 55}, {-1, 0}}},
    // ---- dark ones, added in 1.1: family of "Low stab", with the filter low and little above 800 Hz
    // Low stab an octave deeper in feeling: more sub, slower, no dirt
    {"Deep stab", {{pLevel, -2}, {pChord, 6}, {pSub, 50}, {pDetune, 9}, {pCutoff, 210}, {pReso, 34}, {pEnvAmt, 1.9}, {pEnvDec, .18}, {pDecay, .3}, {pRelease, .25}, {pEchoTone, 1300}, {pWow, 24}, {pPlate, 38}, {pDamp, 70}, {pHiss, 15}, {pCrackle, 10}, {-1, 0}}},
    // busier, through a hot drive: a wall behind the kick
    {"Basement", {{pLevel, -2}, {pRhythm, 5}, {pGate, .8}, {pChord, 2}, {pBlend, 45}, {pSub, 35}, {pDrive, 15}, {pCutoff, 230}, {pReso, 30}, {pEnvAmt, 1.7}, {pEnvDec, .11}, {pDecay, .18}, {pSustain, 0}, {pTime, 2}, {pSend, 45}, {pFeedback, 62}, {pEchoTone, 1200}, {pEchoDrive, 50}, {pPlate, 30}, {pSize, 50}, {pDamp, 75}, {pWash, 6}, {pPump, 40}, {-1, 0}}},
    // the crackle of a fire that is nearly out: band-pass, no lows
    {"Embers", {{pLevel, -5}, {pRhythm, 1}, {pGate, 1}, {pChord, 3}, {pInvert, 1}, {pBlend, 10}, {pDetune, 15}, {pSub, 0}, {pDrive, 11}, {pFilter, 1}, {pCutoff, 250}, {pReso, 42}, {pEnvAmt, 1.1}, {pEnvDec, .2}, {pDecay, .35}, {pRelease, .3}, {pLfoShape, 1}, {pLfoRate, .1}, {pLfoDepth, 1}, {pTime, 8}, {pSend, 70}, {pFeedback, 84}, {pEchoTone, 1100}, {pWow, 48}, {pPlate, 50}, {pSize, 80}, {pDamp, 72}, {pWash, 22}, {pHiss, 40}, {pCrackle, 75}, {-1, 0}}},
    // off the beat and pushed down hard by the kick
    {"Night shift", {{pLevel, 2}, {pRhythm, 3}, {pGate, 1.2}, {pChord, 3}, {pBlend, 30}, {pSub, 20}, {pCutoff, 260}, {pReso, 36}, {pEnvAmt, 1.8}, {pEnvDec, .15}, {pDecay, .26}, {pLfoDepth, .7}, {pTime, 5}, {pSend, 50}, {pFeedback, 70}, {pEchoTone, 1500}, {pPlate, 35}, {pDamp, 65}, {pWash, 20}, {pPump, 75}, {pPumpShape, 1.6}, {-1, 0}}},
    // one stab in two bars that rolls out slowly
    {"Black tide", {{pLevel, -8}, {pRhythm, 4}, {pLength, 1}, {pHits, 1}, {pGate, 4}, {pChord, 6}, {pDetune, 19}, {pSub, 35}, {pAttack, .01}, {pDecay, .9}, {pSustain, 20}, {pRelease, 1.2}, {pDrive, 9}, {pCutoff, 200}, {pReso, 44}, {pEnvAmt, 1.5}, {pEnvDec, .5}, {pLfoShape, 1}, {pLfoRate, .08}, {pLfoDepth, .9}, {pTime, 9}, {pSend, 78}, {pFeedback, 88}, {pEchoTone, 950}, {pEchoDrive, 40}, {pWow, 55}, {pPlate, 60}, {pSize, 92}, {pDamp, 78}, {pWash, 45}, {pWashDec, 85}, {pWetLow, 80}, {-1, 0}}},
    // bare fifths with a ringing filter in a big hard room
    {"Iron door", {{pLevel, -6}, {pRhythm, 8}, {pGate, .5}, {pChord, 5}, {pBlend, 80}, {pDetune, 5}, {pSub, 45}, {pDrive, 13}, {pCutoff, 165}, {pReso, 66}, {pEnvAmt, 2.1}, {pEnvDec, .08}, {pDecay, .15}, {pSustain, 0}, {pRelease, .1}, {pLfoDepth, 0}, {pTime, 5}, {pSend, 30}, {pFeedback, 55}, {pEchoTone, 1600}, {pWow, 12}, {pPlate, 72}, {pSize, 78}, {pDamp, 55}, {pWash, 10}, {pWetLow, 100}, {-1, 0}}},
    // rolling and shuffled, always under the surface
    {"Last train", {{pLevel, 0}, {pRhythm, 9}, {pLength, 1}, {pVary, 35}, {pGate, .6}, {pChord, 2}, {pInvert, 1}, {pBlend, 55}, {pDetune, 7}, {pSub, 25}, {pDrive, 8}, {pCutoff, 240}, {pReso, 46}, {pEnvAmt, 1.6}, {pEnvDec, .09}, {pDecay, .14}, {pSustain, 0}, {pRelease, .12}, {pLfoRate, .09}, {pLfoDepth, 1}, {pTime, 2}, {pSend, 38}, {pFeedback, 58}, {pEchoTone, 1400}, {pPlate, 25}, {pSize, 55}, {pDamp, 70}, {pWash, 8}, {pSwing, 58}, {pPump, 30}, {-1, 0}}},
    // more sub than chord: can take the place of a bass line
    {"Undertow", {{pLevel, -7}, {pRhythm, 5}, {pGate, 1.6}, {pChord, 1}, {pBlend, 0}, {pDetune, 8}, {pSub, 90}, {pDrive, 7}, {pCutoff, 140}, {pReso, 25}, {pEnvAmt, 1.5}, {pEnvDec, .2}, {pDecay, .4}, {pSustain, 25}, {pRelease, .16}, {pLfoDepth, .5}, {pTime, 5}, {pSend, 42}, {pFeedback, 66}, {pEchoTone, 1000}, {pEchoLow, 120}, {pPlate, 28}, {pDamp, 80}, {pWash, 10}, {pPump, 60}, {pHiss, 15}, {pCrackle, 15}, {-1, 0}}},
    // no attack, no edges: only the echo of something
    {"Smoke", {{pLevel, -3}, {pRhythm, 1}, {pGate, 2}, {pChord, 4}, {pDetune, 22}, {pBlend, 5}, {pSub, 10}, {pAttack, .06}, {pDecay, .6}, {pSustain, 20}, {pRelease, .9}, {pDrive, 4}, {pCutoff, 280}, {pReso, 20}, {pEnvAmt, .7}, {pEnvDec, .5}, {pLfoShape, 1}, {pLfoRate, .07}, {pLfoDepth, .8}, {pTime, 8}, {pSend, 85}, {pFeedback, 86}, {pEchoTone, 1000}, {pWow, 65}, {pCross, 50}, {pPlate, 60}, {pSize, 90}, {pDamp, 80}, {pWash, 40}, {pWashDec, 80}, {pDry, 45}, {pHiss, 45}, {-1, 0}}},
    // one stab in four bars, and then you wait
    {"Dead calm", {{pLevel, 0}, {pRhythm, 1}, {pLength, 3}, {pHits, 1}, {pGate, 1.5}, {pChord, 3}, {pDetune, 13}, {pSub, 40}, {pDecay, .5}, {pRelease, .5}, {pDrive, 8}, {pCutoff, 250}, {pReso, 40}, {pEnvAmt, 2}, {pEnvDec, .25}, {pTime, 8}, {pSend, 92}, {pFeedback, 96}, {pEchoTone, 1200}, {pEchoLow, 110}, {pEchoDrive, 35}, {pWow, 45}, {pCross, 70}, {pPlate, 55}, {pSize, 94}, {pDamp, 74}, {pWash, 38}, {pWashDec, 88}, {pWetLow, 90}, {-1, 0}}},
};
inline bool inPatch (int id) { return id != pPatch && id != pPattern && id != pRoot && id != pVolume && id != pSeed && id != pLearn && id != pClear && id != pClock; }
inline void patchValues (int k, double* v) { for (int i = 0; i < kNumParams; i++) v[i] = kDefs[i].def; for (const Change* c = kPatches[k].c; c->id >= 0; c++) v[c->id] = c->v; v[pPatch] = k; }

// ================================================================== small tools
struct Rng { uint32_t s = 0x1F123BB5u; double uni () { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (s >> 8) * (1.0 / 16777216.0); } double bi () { return uni () * 2 - 1; } };
struct Pole { double z = 0; double low (double x, double c) { return z += (x - z) * c; } };
inline double coef (double hz, double sr) { return 1 - std::exp (-2 * kPi * std::min (hz, sr * .45) / sr); }
struct Glide { double v = 0; bool on = false; double to (double x, double c) { if (!on) { v = x; on = true; } return v += (x - v) * c; } };

// ================================================================== the pattern
// Steps are 16ths. There are three kinds of step: on the beat, the 8th between beats, and the 16ths around
// those. Syncopate decides how many hits go to the later kinds; hits of one kind can only move to steps of
// the same kind, so a pattern keeps its character while it varies and evolves.
class Pattern {
public:
    static const int kMax = 128;
    double steps[kMax] = {}; int length = 16;
    static int bars (int i) { static const int b[6] = {1, 2, 3, 4, 6, 8}; return b[i]; }
    static int kind (int p) { return p % 4 == 0 ? 0 : p % 2 == 0 ? 1 : 2; }

    // Write the pattern again when one of its knobs moved. "Evolved" changes are then lost.
    void update (const double* p) {
        const int key[7] = {(int)p[pRhythm], (int)p[pLength], (int)p[pHits], (int)std::lround (p[pSync]), (int)std::lround (p[pVary]), (int)p[pSeed], 1};
        if (std::memcmp (key, last, sizeof key) == 0) return;
        std::memcpy (last, key, sizeof key); write (p);
    }
    void write (const double* p) {
        Hit base[16]; int n = 0; const int seed = (int)p[pSeed], rhythm = (int)p[pRhythm]; const double vary = p[pVary] / 100;
        // Hits counts the stabs of the whole pattern. 0 is Auto: a fixed rhythm as written, or three per bar.
        const int nb = bars ((int)p[pLength]), hits = (int)p[pHits]; int total = hits; bool every = false;      // every: nothing left out
        if (rhythm == 0) { if (hits == 0) total = 3 * nb; total = std::min (total, 16 * nb); n = motif ((total + nb - 1) / nb, p[pSync] / 100, seed, base); }
        else { int all = 0; for (int b = 0; b < nb; b++) all += fixed (rhythm, b, base); total = hits == 0 ? all : std::min (hits, all); every = total == all; }
        length = nb * 16; for (double& s : steps) s = 0;
        for (int b = 0; b < nb; b++) {
            if (rhythm != 0) n = fixed (rhythm, b, base);      // some rhythms are longer than a bar
            // which stabs of the bar go first when there are fewer: the soft ones, and then from the end
            int rank[16]; for (int i = 0; i < n; i++) { rank[i] = 0; for (int k = 0; k < n; k++) if (k != i && (base[k].vel > base[i].vel || (base[k].vel == base[i].vel && k < i))) rank[i]++; }
            // share the stabs out evenly; the first bar always gets one
            const int here = every ? n : total / nb + (b * (total % nb) % nb < total % nb);
            bool taken[16] = {}; for (int i = 0; i < n; i++) if (rank[i] < here) taken[base[i].at] = true;
            // the first bar is the anchor, the last one strays most
            const double chance = b ? std::pow (vary, b == nb - 1 ? .6 : 1.2) : 0;
            for (int i = 0; i < n; i++) {
                if (rank[i] >= here) continue;
                int at = base[i].at;
                if (draw (seed, 17, b, i) < chance) { const int q = place (kind (at), taken, at, [&] (int x) { return draw (seed, 19, b, x); }); if (q >= 0) { taken[at] = false; taken[q] = true; at = q; } }
                steps[b * 16 + at] = base[i].vel;
            }
        }
        rng.s = 0x9E3779B9u ^ (uint32_t)(seed * 7919);      // the same seed evolves the same way
    }
    // The pattern has come round: move a few hits to another step of the same kind. Bars that share a hit
    // mostly move together, or a long pattern would fall apart.
    void evolve (double amount, double vary) {
        int on[kMax], n = 0; for (int i = 0; i < length; i++) if (steps[i] > 0) on[n++] = i;
        if (n == 0) return;
        const double x = n * amount * .5; int moves = (int)x; if (rng.uni () < x - moves) moves++;
        for (; moves > 0; moves--) {
            n = 0; for (int i = 0; i < length; i++) if (steps[i] > 0) on[n++] = i;
            const int i = on[std::min (n - 1, (int)(rng.uni () * n))], bar = i / 16, at = i % 16; bool taken[16]; for (int k = 0; k < 16; k++) taken[k] = steps[bar * 16 + k] > 0;
            const int q = place (kind (at), taken, at, [&] (int) { return rng.uni (); }); if (q < 0) continue;
            const bool together = rng.uni () >= vary;
            for (int b = 0; b < length / 16; b++) if ((b == bar || together) && steps[b * 16 + at] > 0 && steps[b * 16 + q] == 0) { steps[b * 16 + q] = steps[b * 16 + at]; steps[b * 16 + at] = 0; }
        }
    }
private:
    struct Hit { int at; double vel; };
    // a number from 0 to 1 that is always the same for the same arguments
    static double draw (int a, int b, int c, int d = -1) { uint32_t h = 2166136261u; for (int x : {a, b, c, d}) { if (x < 0) break; h = (h ^ (uint32_t)x) * 16777619u; h ^= h >> 13; h *= 0x5bd1e995u; h ^= h >> 15; } return h / 4294967296.0; }
    // the best free step of a kind: hits keep apart, and the beat after a syncope stays empty
    template <class F> static int place (int k, const bool* taken, int avoid, F noise) {
        int best = -1; double top = -9;
        for (int p = 0; p < 16; p++) {
            if (kind (p) != k || taken[p] || p == avoid) continue;
            double s = noise (p); for (int q = 0; q < 16; q++) if (taken[q]) { const int a = std::abs (p - q), g = std::min (a, 16 - a); if (g == 1) s -= .7; else if (g == 2) s -= .3; }
            if (k && taken[(p + 4 - p % 4) % 16]) s -= .4;
            if (s > top) { top = s; best = p; }
        }
        return best;
    }
    static int motif (int n, double sync, int seed, Hit* out) {
        const int off = (int)std::lround (n * sync), six = (int)std::lround (off * sync); int want[16], c = 0; bool taken[16] = {};
        for (int i = 0; i < n; i++) want[i] = i < six ? 2 : i < off ? 1 : 0;
        for (int i = 0; i < n; i++) std::swap (want[i], want[i + (int)(draw (seed, 7, i) * (n - i))]);
        static const int order[3][3] = {{0, 1, 2}, {1, 2, 0}, {2, 1, 0}};      // a full kind spills into its neighbour
        for (int i = 0; i < n; i++) for (int k : order[want[i]]) { const int p = place (k, taken, -1, [&] (int q) { return draw (seed, 11, q); }); if (p < 0) continue; taken[p] = true; out[c++] = {p, i && draw (seed, 13, i) < .35 ? .55 : .9}; break; }
        return c;
    }
    // The fixed rhythms. X = full, o = soft. b is the bar, for the rhythms that are longer than one.
    //   1 to 9    the first set: 1, 2, 4 and 6 are from the browser page, the others from general knowledge
    //   10 to 18  added in 1.2 after reading up on where chords go in dub techno and its relatives
    //     10, 11  Step Atlas, "Dub Techno": groove A (3, 11) and variation B, with a third stab on 15
    //     12      Lessons in Live: the "and" of 2 and of 4
    //     13      Soda Music: the 3-3-2 figure twice in a bar
    //     14      Berklee, "Bubblin'": reggae organ, chop on 2 and 4, soft upbeats around it
    //     15      own, after Attack Magazine: no stabs on the beats, weight on the 16ths next to them
    //     16      own, after Name on the Beat: the last stab of every second bar comes a 16th early
    //     17, 18  own, after Lessons in Live: a cycle of 3 or 5 steps that shifts against the bar
    static int fixed (int r, int b, Hit* out) {
        static const char* const t[17] = {"", "...X..o...X.....", "..X.............", "..X...X...X...X.", "X......o........", "X..X..X.........", "..X..oX...X..oX.", "....X.......X...", "...X.........oX.", "..Xo..X..oX...Xo",
            "..X.......X.....", "..X.......X...X.", "......X.......X.", "X..X..X.X..X..X.", "..o.X.o...o.X.o.", "...X...o.X...o..", "..X.......X....."};
        int n = 0;
        if (r >= 17) { const int every = r == 17 ? 3 : 5; for (int i = 0; i < 16; i++) if ((b * 16 + i) % every == 0) out[n++] = {i, .9}; return n; }
        const char* const x = r == 16 && b % 2 == 1 ? "..X......X......" : t[r];
        for (int i = 0; i < 16; i++) if (x[i] != '.') out[n++] = {i, x[i] == 'X' ? .9 : .55};
        return n;
    }
    int last[7] = {}; Rng rng;
};

// ================================================================== one key
class Voice {
public:
    int note = -1, notes = 0; bool held = false; double env = 0; unsigned born = 0;
    void start (int key, double v, const int* iv, int count, const double* p, double sr, unsigned order, Rng& rng) {
        const bool fresh = env < 1e-4;      // a voice that still sounds goes on from where it is: no click
        note = key; vel = v; notes = count; held = true; rising = true; born = order;
        static const double side[3] = {0, 1, -1};
        for (int c = 0; c < count; c++) {
            for (int o = 0; o < 3; o++) { Osc& q = osc[c][o]; q.inc = hz (key + iv[c] + side[o] * p[pDetune] / 100) / sr; if (fresh) q.ph = rng.uni (); }
            sub[c].inc = hz (key + iv[c] - 12) / sr; if (fresh) sub[c].ph = 0;
        }
        for (int c = 0; c < count; c++) for (int o = 0; o < 3; o++) osc[c][o].inc = std::min (.45, osc[c][o].inc);
    }
    void stop () { held = false; rising = false; }
    bool sounding () const { return env > 1e-5 || rising; }
    // adds n samples. att per sample; dec and rel are multipliers per sample
    void render (double* L, double* R, int n, const double* p, double att, double dec, double rel) {
        const double sus = p[pSustain] / 100, blend = p[pBlend] / 100, sb = p[pSub] / 100 * 1.5, g = vel * .5 / std::sqrt ((double)notes);
        for (int i = 0; i < n; i++) {
            if (rising) { env += att; if (env >= 1) { env = 1; rising = false; } } else if (held) env = sus + (env - sus) * dec; else env *= rel;
            double l = 0, r = 0;
            for (int c = 0; c < notes; c++) {
                const double a = osc[c][0].tick (blend), b = osc[c][1].tick (blend), d = osc[c][2].tick (blend), s = sub[c].sine () * sb;
                l += .55 * a + .62 * b + .3 * d + s; r += .55 * a + .3 * b + .62 * d + s;      // the detuned pair sits left and right
            }
            L[i] += l * env * g; R[i] += r * env * g;
        }
        if (!held && env < 1e-5) { env = 0; note = -1; }
    }
    static double hz (double n) { return 440 * std::exp2 ((n - 69) / 12); }
private:
    struct Osc {
        double ph = 0, inc = 0;
        // corner rounding against aliasing (polyBLEP)
        static double fix (double t, double d) { if (t < d) { t /= d; return t + t - t * t - 1; } if (t > 1 - d) { t = (t - 1) / d; return t * t + t + t + 1; } return 0; }
        double tick (double blend) {
            const double half = ph < .5 ? ph + .5 : ph - .5, e = fix (ph, inc), saw = 2 * ph - 1 - e, sq = (ph < .5 ? 1 : -1) + e - fix (half, inc);
            ph += inc; ph -= ph >= 1; return saw * (1 - blend) + sq * blend * .8;
        }
        // the sub: a sine with a little third harmonic, so that it is heard on small speakers too
        double sine () { const double s = std::sin (2 * kPi * ph); ph += inc; ph -= ph >= 1; return s * (1.12 - .3 * s * s); }
    };
    Osc osc[4][3], sub[4]; double vel = 0; bool rising = false;
};

// ================================================================== tape echo
class Tape {
public:
    void setSampleRate (double s) { sr = s; size = 1; while (size < 8.3 * sr) size <<= 1; l.assign (size, 0); r.assign (size, 0); w = 0; time = -1; clear (); }
    // Forget what is on the tape. Wiping megabytes would take too long for one audio block, so the tape only
    // remembers how much of it is new; older parts read as silence.
    void clear () { fresh = 0; for (Pole* p : {&tl, &tr, &hl, &hr}) p->z = 0; }
    double target = 24000, feedback = 0, tone = .2, low = .01, push = 1, wow = 0, cross = 0;
    void tick (double inL, double inR, double& outL, double& outR, double wobble) {
        if (time < 0) time = target;
        time += (target - time) * 5.5 / sr;        // the tape changes speed: the pitch bends for a moment
        const double a = read (l, time * (1 + wobble * wow)), b = read (r, time * (1 - wobble * wow * .8));
        // every pass loses highs and lows and is squeezed by the tape
        double x = tl.low (a, tone), y = tr.low (b, tone); x -= hl.low (x, low); y -= hr.low (y, low);
        x = tape (x) * feedback; y = tape (y) * feedback;
        const double c = cross * .5, il = inL * (1 - c) + inR * c, ir = (inL * c + inR * (1 - c)) * (1 - cross);      // Cross: all of it enters left, and then jumps from side to side
        l[w] = (float)(il + cross * inR * .3 + x * (1 - cross) + y * cross); r[w] = (float)(ir + y * (1 - cross) + x * cross);
        w = (w + 1) & (size - 1); if (fresh < size) fresh++;
        outL = a; outR = b;
    }
private:
    double tape (double x) const { return std::tanh (x * push) / push * (1 + .06 * (push - 1)); }
    double read (const std::vector<float>& b, double d) const { d = std::min (size - 4.0, std::max (2.0, d)); if (d > fresh) return 0; double p = w - d; if (p < 0) p += size; const int i = (int)p; const double f = p - i; return b[i & (size - 1)] * (1 - f) + b[(i + 1) & (size - 1)] * f; }
    std::vector<float> l, r; int size = 1, w = 0, fresh = 0; double sr = 48000, time = -1; Pole tl, tr, hl, hr;
};

// ================================================================== reverb: eight lines that feed each other
class Room {
public:
    void setSampleRate (double s, double scale) { sr = s; k = scale; for (auto& a : ap) std::memset (a, 0, sizeof a); for (auto& a : ln) a.assign (kN, 0); w = 0; mod = 0; clear (); }
    void clear () { fresh = 0; bw.z = 0; for (double& d : dz) d = 0; }      // as in Tape
    // t60 in seconds, dark = cutoff of the damping in the lines
    void setup (double t60, double dark) { damp = coef (dark, sr); for (int i = 0; i < 8; i++) keep[i] = std::pow (10, -3 * len (i) / t60); }
    void tick (double x, double& L, double& R) {
        x = bw.low (x, .75);
        static const double at[4] = {.0043, .0069, .0113, .0157};
        for (int i = 0; i < 4; i++) { const int d = (int)(at[i] * k * sr); const double z = d > fresh ? 0 : ap[i][(w - d) & (kA - 1)], v = x + z * .62; ap[i][w & (kA - 1)] = (float)v; x = z - v * .62; }      // smears the start
        mod += .31 / sr; mod -= mod >= 1; const double m = std::sin (2 * kPi * mod) * .00022 * sr;       // slow movement against ringing
        double o[8], sum = 0;
        for (int i = 0; i < 8; i++) { double d = len (i) * sr + (i & 1 ? m : -m), p = w - d; const long f = (long)std::floor (p); const double u = p - f, y = d > fresh ? 0 : ln[i][f & (kN - 1)] * (1 - u) + ln[i][(f + 1) & (kN - 1)] * u; dz[i] += (y - dz[i]) * damp; o[i] = dz[i] * keep[i]; sum += o[i]; }
        for (int i = 0; i < 8; i++) ln[i][w & (kN - 1)] = (float)(o[i] - sum * .25 + (i & 2 ? -x : x) * .5);
        w = (w + 1) & (kN - 1); if (fresh < kN) fresh++;
        L = (o[0] - o[2] + o[4] - o[6]) * .8; R = (o[1] - o[3] + o[5] - o[7]) * .8;
    }
private:
    double len (int i) const { static const double t[8] = {.0311, .0353, .0397, .0443, .0491, .0547, .0601, .0671}; return t[i] * k; }
    static const int kN = 1 << 15, kA = 1 << 13; std::vector<float> ln[8]; float ap[4][kA]; int w = 0, fresh = 0; double sr = 48000, k = 1, keep[8] = {}, dz[8] = {}, damp = .5, mod = 0; Pole bw;
};

// ================================================================== everything together
class Engine {
public:
    double p[kNumParams]; Pattern pattern;
    int learned[4] = {0, 3, 7, 10}, learnedCount = 4;
    Engine () { for (int i = 0; i < kNumParams; i++) p[i] = kDefs[i].def; setSampleRate (48000); }
    void setSampleRate (double s) { sr = s > 1000 ? std::min (s, 192000.0) : 48000; tape.setSampleRate (sr); plate.setSampleRate (sr, 1); wash.setSampleRate (sr, 1.75); reset (); }
    void reset () { clear (); lastStep = -1; expected = -1e9; freePpq = 0; wasPlaying = false; nq = 0; patNote = -1; offIn = -1; for (Voice& v : vs) v = Voice (); lim = 0; smooth = false; lfoPh = 0; wowT = 0; learning = false; wasClear = false; }
    // Silences every echo and tail at once, also of notes that were let go. Keys you still hold go on.
    void clear () { tape.clear (); plate.clear (); wash.clear (); for (Voice& v : vs) if (!v.held) v = Voice (); for (double* z : {f1, f2}) z[0] = z[1] = 0; fenv = 0; for (Pole* q : {&wl, &wr, &hs, &hs2, &sl, &sr2}) q->z = 0; crack = 0; }

    void noteOn (int n, double v, int at) { push ({at, n, v, true}); }
    void noteOff (int n, int at) { push ({at, n, 0, false}); }
    int active () const { int c = 0; for (const Voice& v : vs) c += v.sounding (); return c; }

    void process (float* L, float* R, int n, bool hostPlaying, double hostPpq, double tempo, int num = 4, int den = 4) {
        if (!(tempo >= 20 && tempo <= 400)) tempo = 120;
        const double per = tempo / (60 * sr), stepLen = .25 / per; int perBar = den > 0 ? num * 16 / den : 16; if (perBar < 1 || perBar > 64) perBar = 16;
        const bool freeRun = p[pClock] > .5, playing = hostPlaying || freeRun, pat = p[pPattern] > .5;
        // ---- tools: Clear acts when it is turned on; Learn collects the keys you hold
        const bool cl = p[pClear] > .5; if (cl && !wasClear) clear ();
        wasClear = cl; const bool le = p[pLearn] > .5; if (le && !learning) nLearn = 0;
        learning = le;
        pattern.update (p);
        // ---- clock: find the 16ths in this block
        if (playing && !wasPlaying) { lastStep = -1; expected = -1e9; if (!hostPlaying) freePpq = 0; count = -1; pattern.write (p); lfoPh = 0; }
        if (!playing && wasPlaying) { releasePattern (0); int k = 0; for (int i = 0; i < nq; i++) if (!q[i].fromPattern) q[k++] = q[i]; nq = k; }
        wasPlaying = playing; double ppq = hostPlaying ? hostPpq : freePpq;
        if (playing && ppq >= -1e-9) {
            if (std::fabs (ppq - expected) > .01) lastStep = -1;      // the host looped or jumped
            const double end = ppq + n * per;
            for (long long i = (long long)std::ceil (ppq * 4 - 1e-7); i * .25 < end - 1e-9; i++) {
                if (i == lastStep) continue;
                lastStep = i; step ((int)(i % perBar), std::min (n - 1, std::max (0, (int)((i * .25 - ppq) / per))), stepLen, pat, perBar == 16);
            }
            expected = end; if (!hostPlaying) freePpq = end;
        } else expected = -1e9;
        if (!pat && patNote >= 0) releasePattern (0);

        // ---- knobs that stay the same during the block
        const double att = 1 / (p[pAttack] * sr), dec = std::exp (-4.6 / (p[pDecay] * sr)), rel = std::exp (-4.6 / (p[pRelease] * sr));
        static const double beats[11] = {.25, 1 / 3., .375, .5, 2 / 3., .75, 1, 4 / 3., 1.5, 2, 4};
        const int ti = (int)p[pTime]; tape.target = std::min (8 * sr, ti == 11 ? p[pFree] / 1000 * sr : beats[ti] / per); tape.feedback = p[pFeedback] / 100; tape.tone = coef (p[pEchoTone], sr); tape.low = coef (p[pEchoLow], sr);
        tape.push = 1 + 5 * sq (p[pEchoDrive] / 100); tape.wow = p[pWow] / 100 * .0072; tape.cross = p[pCross] / 100;
        plate.setup (.5 * std::pow (16, p[pSize] / 100), 9500 * std::pow (.11, p[pDamp] / 100)); wash.setup (2.5 * std::pow (10, p[pWashDec] / 100), 1900);
        const double tDrive = std::pow (10, p[pDrive] / 20), tVol = p[pVolume] <= -39.9 ? 0 : std::pow (10, (p[pVolume] + p[pLevel]) / 20) * 1.5, sm = smooth ? 1 - std::exp (-1 / (.012 * sr)) : 1; smooth = true;
        const double tSend = p[pSend] / 100, tPlate = p[pPlate] / 100 * 1.3, tWash = p[pWash] / 100 * 1.5, tDry = p[pDry] / 100, tWid = p[pWidth] / 100, tPump = p[pPump] / 100;
        const double wetC = coef (p[pWetLow], sr), envC = std::exp (-4.6 / (p[pEnvDec] * sr)), k = 1 / (.55 + 11 * std::pow (p[pReso] / 100, 2.2)), rate = p[pLfoRate], depth = p[pLfoDepth] * .5;
        const int type = (int)p[pFilter], shape = (int)p[pLfoShape]; const double hiss = playing ? p[pHiss] / 100 * .026 : 0, crk = playing ? p[pCrackle] / 100 * .32 : 0;      // only while the music plays
        const double c6 = coef (6000, sr), c2 = coef (150, sr), limRel = std::exp (-1 / (.15 * sr)), cutC = 1 - std::exp (-kSub / (.012 * sr));

        for (int done = 0; done < n;) {
            int run = std::min (n - done, (int)kSub);
            // ---- notes that are due; the run stops where the next one falls
            for (;;) { int best = -1; for (int i = 0; i < nq; i++) if (q[i].at <= 0 && (best < 0 || q[i].order < q[best].order)) best = i; if (best < 0) break; const Ev e = q[best]; q[best] = q[--nq]; play (e); }
            for (int i = 0; i < nq; i++) run = std::min (run, q[i].at);
            if (offIn >= 0) { if (offIn == 0) releasePattern (0); else run = std::min (run, offIn); }
            for (int i = 0; i < nq; i++) q[i].at -= run;
            if (offIn > 0) offIn -= run;
            double vl[kSub] = {}, vr[kSub] = {}; for (Voice& v : vs) if (v.sounding ()) v.render (vl, vr, run, p, att, dec, rel);

            // ---- filter position: knob, slow movement, and the push of each new note. While Maschine plays, the
            // movement follows the position in the song, so that a song sounds the same every time.
            const double at = ppq + done * per; if (playing) { const double t = at / tempo * 60 * rate; lfoPh = t; } else lfoPh += rate * run / sr;
            const double lfo = shape ? wander (lfoPh) : std::sin (2 * kPi * lfoPh);
            const double cut = cutG.to (std::log2 (p[pCutoff]) + lfo * depth, cutC);
            for (int i = 0; i < run; i++) {
                fenv *= envC; fpush += (fenv - fpush) * fastC ();
                const double g = std::tan (kPi * std::min (sr * .45, std::max (16.0, std::exp2 (cut + fpush * p[pEnvAmt]))) / sr), a1 = 1 / (1 + g * (g + k));
                // ---- drive, a little lopsided, then the filter
                drv += (tDrive - drv) * sm; double x = warm (vl[i] * drv), y = warm (vr[i] * drv);
                x = filt (f1, x, g, k, a1, type); y = filt (f2, y, g, k, a1, type);
                // ---- echo and rooms
                wowT += 1 / sr; if (wowT > 1000) wowT -= 1000;
                const double wob = .75 * std::sin (2 * kPi * .61 * wowT) + .25 * std::sin (2 * kPi * 2.47 * wowT);
                snd += (tSend - snd) * sm; double eL, eR, pL, pR, wL = 0, wR = 0; tape.tick (x * snd, y * snd, eL, eR, wob);
                plate.tick ((eL + eR) * .42 + (x + y) * .1, pL, pR); plt += (tPlate - plt) * sm; double wetL = eL + pL * plt, wetR = eR + pR * plt;
                wetL -= wl.low (wetL, wetC); wetR -= wr.low (wetR, wetC);
                dry += (tDry - dry) * sm; double l = x * dry + wetL, r = y * dry + wetR;
                wsh += (tWash - wsh) * sm; if (wsh > 1e-4 || tWash > 0) { wash.tick ((l + r) * .3, wL, wR); l += (wL - sl.low (wL, c2)) * wsh; r += (wR - sr2.low (wR, c2)) * wsh; }
                // ---- pump: down on every beat, and up again
                pmp += (tPump - pmp) * sm;
                if (pmp > 1e-4 && playing) { const double b = at + i * per, f = b - std::floor (b), duck = 1 - pmp * std::pow (1 - f, p[pPumpShape]); pg += (duck - pg) * .02; } else pg += (1 - pg) * .001;
                l *= pg; r *= pg;
                // ---- width, dirt, volume, and a limiter for the peaks
                wid += (tWid - wid) * sm; const double mid = (l + r) * .5, side = (l - r) * .5 * wid; l = mid + side; r = mid - side;
                if (hiss > 0 || crk > 0) { const double h1 = hs.low (rng.bi (), c6), h2 = hs2.low (rng.bi (), c6); if (rng.uni () < 11 / sr) crack = rng.bi () * sq (rng.uni ()); crack *= .6; l += h1 * hiss + crack * crk; r += h2 * hiss + crack * crk * .8; }
                vol += (tVol - vol) * sm; l *= vol; r *= vol;
                lim = std::max (std::max (std::fabs (l), std::fabs (r)), lim * limRel); if (lim > .944) { const double q = .944 / lim; l *= q; r *= q; }
                L[done + i] = (float)l; R[done + i] = (float)r;
            }
            done += run;
        }
    }
private:
    struct Ev { int at, note; double vel; bool on; bool fromPattern = false; unsigned order = 0; };
    static double sq (double x) { return x * x; }
    double fastC () const { return 1 - std::exp (-1 / (.0008 * sr)); }
    static double warm (double x) { static const double rest = std::tanh (.12); return (std::tanh (x + .12) - rest) / (1 - rest * rest); }
    static double filt (double* z, double x, double g, double k, double a1, int type) { const double hp = (x - (g + k) * z[0] - z[1]) * a1, bp = g * hp + z[0], lp = g * bp + z[1]; z[0] = g * hp + bp; z[1] = g * bp + lp; return type == 0 ? lp : type == 1 ? bp * std::sqrt (k) * 1.4 : hp; }
    // smooth random movement: another target every cycle
    static double wander (double t) { const double c = std::floor (t), f = t - c, u = f * f * (3 - 2 * f); const auto v = [] (long long n) { uint32_t h = (uint32_t)n * 2654435761u + 77u; h ^= h >> 15; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16; return h / 2147483648.0 - 1; }; return v ((long long)c) * (1 - u) + v ((long long)c + 1) * u; }
    void push (Ev e) { if (nq < kQ) { e.at = std::max (0, e.at); e.order = ++orders; q[nq++] = e; } }

    // One 16th of the pattern. Maschine often loops a short pattern, so the steps are counted here.
    void step (int inBar, int off, double stepLen, bool pat, bool fourFour) {
        if (count < 0) count = inBar & 15; else count++;
        // after a jump to another place in the song: keep in step with the bar
        if (fourFour && count % 16 != inBar) count = inBar == 0 ? (count / 16 + 1) * 16 : count / 16 * 16 + inBar;
        if (count >= pattern.length) { count = count % 16 < pattern.length ? count % 16 : 0; if (p[pEvolve] > 0) pattern.evolve (p[pEvolve] / 100, p[pVary] / 100); }
        const double v = pattern.steps[count]; if (!pat || v <= 0) return;
        const double late = inBar & 1 ? (p[pSwing] / 50 - 1) * stepLen : 0;
        gateLen = std::max (1, (int)(p[pGate] * stepLen)); Ev e {off + (int)late, (int)p[pRoot], v, true, true}; push (e);
    }
    void releasePattern (int) { if (patNote >= 0) for (Voice& v : vs) if (v.held && v.note == patNote) v.stop (); patNote = -1; offIn = -1; }
    void play (const Ev& e) {
        if (!e.on) { for (Voice& v : vs) if (v.held && v.note == e.note) v.stop (); return; }
        if (learning && !e.fromPattern) learn (e.note);
        if (e.fromPattern) { releasePattern (0); patNote = e.note; offIn = gateLen; }
        int iv[4], c = chord (iv); if (learning && !e.fromPattern) { iv[0] = 0; c = 1; }      // while learning you hear single notes
        Voice* to = nullptr; for (Voice& v : vs) if (v.note == e.note && v.sounding ()) to = &v;
        if (!to) for (Voice& v : vs) if (!v.sounding ()) { to = &v; break; }
        if (!to) { to = vs; for (Voice& v : vs) if (v.born < to->born) to = &v; }
        to->start (e.note, e.vel, iv, c, p, sr, ++orders, rng); fenv = std::max (fenv, .35 + .65 * e.vel);
    }
    int chord (int* iv) const {
        static const int t[9][5] = {{1, 0}, {3, 0, 3, 7}, {4, 0, 3, 7, 10}, {4, 0, 3, 10, 14}, {4, 0, 5, 7, 14}, {3, 0, 7, 12}, {4, 0, 3, 10, 17}, {4, 0, 4, 7, 11}, {3, 0, 2, 7}};
        const int k = (int)p[pChord]; int c; if (k == 9) { c = learnedCount; for (int i = 0; i < c; i++) iv[i] = learned[i]; } else { c = t[k][0]; for (int i = 0; i < c; i++) iv[i] = t[k][i + 1]; }
        for (int i = 0; i < std::min (c - 1, (int)p[pInvert]); i++) { int lo = 0; for (int j = 1; j < c; j++) if (iv[j] < iv[lo]) lo = j; iv[lo] += 12; }      // inversion: the lowest note goes up an octave
        return c;
    }
    void learn (int note) {      // the lowest key becomes the root
        for (int i = 0; i < nLearn; i++) if (heldKeys[i] == note) return;
        if (nLearn == 4) nLearn = 0;
        heldKeys[nLearn++] = note; int s[4]; for (int i = 0; i < nLearn; i++) s[i] = heldKeys[i];
        for (int i = 1; i < nLearn; i++) for (int j = i; j > 0 && s[j] < s[j - 1]; j--) std::swap (s[j], s[j - 1]);
         for (int i = 0; i < nLearn; i++) learned[i] = s[i] - s[0]; learnedCount = nLearn;
    }
    static const int kQ = 128, kSub = 16;
    Voice vs[8]; Tape tape; Room plate, wash; Rng rng; Ev q[kQ]; int nq = 0; unsigned orders = 0; int heldKeys[4], nLearn = 0; bool learning = false, wasClear = false;
    double sr = 48000, expected = -1e9, freePpq = 0; long long lastStep = -1; int count = -1, patNote = -1, offIn = -1, gateLen = 1; bool wasPlaying = false, smooth = false;
    double f1[2] = {}, f2[2] = {}, fenv = 0, fpush = 0, lfoPh = 0, wowT = 0, drv = 1, snd = 0, plt = 0, wsh = 0, dry = 1, wid = 1, pmp = 0, pg = 1, vol = 0, lim = 0, crack = 0; Pole wl, wr, hs, hs2, sl, sr2; Glide cutG;
};
} // namespace gloed
