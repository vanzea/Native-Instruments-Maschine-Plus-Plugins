// KROES - every parameter of a patch: id (as in patch files), label, module, kind, range, default, unit, the labels
// of a choice, and when the panel shows it (a choice parameter and the set of its values that make it relevant).
//
// Conventions: decay and release times are T60 (the time to fall 60 dB); attack times are the time to the peak;
// "level" values are linear gains unless the unit says dB; pitch offsets are semitones; log parameters move
// geometrically (filter cutoffs, times) when modulated.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

namespace kr {

enum Group {
  G_PLAY, G_OSC1, G_OSC2, G_NOISE1, G_NOISE2, G_CLICK, G_RES, G_FILTER, G_DRIVE, G_EQ, G_AMP, G_LOOP, G_PITCH,
  G_MOD1, G_MOD2, G_LFO1, G_LFO2, G_PAT, G_MACRO, G_OUT, G_ENS, G_ECHO, G_SPACE, G_SPRING, G_CHAR, G_BUS, G_MASTER, G_FLOOR, NUM_GROUPS
};
inline const char* groupName(int g) {
  static const char* N[NUM_GROUPS] = {"PLAY", "OSC 1", "OSC 2", "NOISE 1", "NOISE 2", "CLICK", "RESONATOR", "FILTER", "DRIVE", "EQ", "AMP", "LOOP",
                                      "PITCH", "MOD 1", "MOD 2", "LFO 1", "LFO 2", "PATTERN", "MACROS", "OUT", "ENSEMBLE", "ECHO", "SPACE",
                                      "SPRING", "CHARACTER", "DRUM BUS", "MASTER", "FLOOR"};
  return g >= 0 && g < NUM_GROUPS ? N[g] : "";
}
// groups that belong to the rack (one per instance) rather than to a voice
inline bool rackGroup(int g) { return g == G_ENS || g == G_ECHO || g == G_SPACE || g == G_SPRING || g == G_CHAR || g == G_BUS || g == G_MASTER || g == G_FLOOR; }
enum Kind { K_LIN, K_LOG, K_INT, K_ENUM, K_BOOL };

// choice values
enum PlayMode { PM_POLY, PM_MONO, PM_KIT, PM_CHORD, PM_DRONE };
enum Trigger { TR_GATED, TR_ONESHOT };
enum OscMode { OSC_DCO, OSC_WAVE, OSC_PARTIALS, OSC_CLUSTER, OSC_FM, OSC_PROGRAM, OSC_GENDY, OSC_SAMPLE };
enum DcoWave { W_MORPH, W_SINE, W_TRI, W_SAW, W_SQUARE, W_PULSE };
enum Route { R_RES, R_FILTER, R_AMP };
enum NoiseType { N_WHITE, N_PINK, N_BROWN, N_LFSR, N_HENON, N_CRACKLE, N_DUST };
enum ClickMode { C_IMPULSE, C_PULSE, C_MALLET, C_KNOCK, C_BURST };
enum ResMode { RM_MODAL, RM_COMB, RM_PINGED };
enum FilterType { F_CLEAN, F_ANALOG, F_LPG };
enum FilterMode { FM_LP, FM_BP, FM_HP, FM_NOTCH, FM_PEAK, FM_LSHELF, FM_HSHELF };
enum DriveShape { D_TANH, D_ASYM, D_FOLD, D_CLIP, D_TRANSFORMER };
enum EnvCurve { AC_LINEAR, AC_EXP, AC_ANALOG, AC_QUAD };
enum PitchCurve { PC_SHAPED, PC_EXP, PC_LINHZ };
enum LfoShape { L_SINE, L_TRI, L_SQUARE, L_SAW, L_RAMP, L_SH, L_SMOOTH, L_CHAOS };
enum SampleSrc { S_CHORD, S_COPY, S_DATA, S_HAZE, S_METAL };
enum SpaceMode { SP_SPRING, SP_HALL, SP_INDUSTRIAL, SP_ROOM, SP_FDN };
enum EchoMode { E_TAPE, E_PINGPONG };
enum DuckRole { DK_NONE, DK_DUCKS, DK_DUCKED };

// X(name, id, label, group, kind, min, max, default, unit, choice labels, shown-when parameter (-1: always), value mask)
#define KR_SRC_COMMON(X, P, S, G, ON, ROUTE)                                                                                  \
  X(P##_ON, S ".on", "On", G, K_BOOL, 0, 1, ON, "", "", -1, 0)                                                             \
  X(P##_LEVEL, S ".level", "Level", G, K_LIN, 0, 2, 0.8f, "", "", -1, 0)                                                   \
  X(P##_ROUTE, S ".route", "Into", G, K_ENUM, 0, 2, ROUTE, "", "Resonator|Filter|Amp", -1, 0)                              \
  X(P##_PAN, S ".pan", "Pan", G, K_LIN, -1, 1, 0, "", "", -1, 0)                                                           \
  X(P##_DELAY, S ".delay", "Delay", G, K_LOG, 0, 4, 0, "s", "", -1, 0)                                                     \
  X(P##_ATTACK, S ".attack", "Attack", G, K_LOG, 0, 8, 0, "s", "", -1, 0)                                                  \
  X(P##_ACURVE, S ".acurve", "Attack curve", G, K_ENUM, 0, 3, 0, "", "Linear|Exponential|Analog|Quadratic", -1, 0)         \
  X(P##_HOLD, S ".hold", "Hold", G, K_LOG, 0, 8, 0, "s", "", -1, 0)                                                        \
  X(P##_DECAY, S ".decay", "Decay", G, K_LOG, 0.001f, 60, 10, "s", "", -1, 0)                                              \
  X(P##_DCURVE, S ".dcurve", "Decay curve", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                              \
  X(P##_BREAK, S ".break", "Break level", G, K_LIN, 0, 1, 1, "", "", -1, 0)                                                \
  X(P##_BTIME, S ".btime", "Break time", G, K_LOG, 0.001f, 10, 0.1f, "s", "", -1, 0)                                       \
  X(P##_SUSTAIN, S ".sustain", "Sustain", G, K_LIN, 0, 1, 1, "", "", -1, 0)

#define KR_OSC(X, P, S, G, ON)                                                                                                \
  KR_SRC_COMMON(X, P, S, G, ON, 1)                                                                                            \
  X(P##_MODE, S ".mode", "Mode", G, K_ENUM, 0, 7, 0, "", "DCO|Wave|Partials|Cluster|FM|Program|GENDYN|Sample", -1, 0)      \
  X(P##_PITCH, S ".pitch", "Pitch", G, K_ENUM, 0, 1, 0, "", "Key|Fixed", -1, 0)                                            \
  X(P##_RATIO, S ".ratio", "Ratio", G, K_LOG, 0.0625f, 16, 1, "x", "", P##_PITCH, 1)                                       \
  X(P##_SEMI, S ".semi", "Semi", G, K_INT, -48, 48, 0, "st", "", -1, 0)                                                    \
  X(P##_FINE, S ".fine", "Fine", G, K_LIN, -100, 100, 0, "ct", "", -1, 0)                                                  \
  X(P##_HZ, S ".hz", "Freq", G, K_LOG, 1, 20000, 440, "Hz", "", P##_PITCH, 2)                                              \
  X(P##_SWEEP, S ".sweep", "Sweep", G, K_LIN, 0, 1, 1, "", "", -1, 0)                                                      \
  X(P##_PHASE, S ".phase", "Phase", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                      \
  X(P##_UNISON, S ".unison", "Unison", G, K_INT, 1, 8, 1, "", "", -1, 0)                                                   \
  X(P##_DETUNE, S ".detune", "Detune", G, K_LIN, 0, 100, 10, "ct", "", -1, 0)                                              \
  X(P##_SPREAD, S ".spread", "Spread", G, K_LIN, 0, 1, 0.5f, "", "", -1, 0)                                                \
  X(P##_DRIFT, S ".drift", "Drift", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                      \
  X(P##_SHADOW, S ".shadow", "Shadow", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                   \
  X(P##_SHADOWHZ, S ".shadowhz", "Shadow Hz", G, K_LIN, -20, 20, 1.2f, "Hz", "", -1, 0)                                    \
  X(P##_SUB, S ".sub", "Sub", G, K_LIN, 0, 1.5f, 0, "", "", -1, 0)                                                         \
  X(P##_SUB2, S ".sub2", "Sub -1", G, K_LIN, 0, 1.5f, 0, "", "", -1, 0)                                                    \
  X(P##_FOLD, S ".fold", "Fold", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                         \
  X(P##_FOLDMIX, S ".foldmix", "Fold mix", G, K_LIN, 0, 1, 1, "", "", -1, 0)                                               \
  X(P##_WARP, S ".warp", "Warp", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                         \
  X(P##_SELFFM, S ".selffm", "Self-FM", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                  \
  X(P##_SYNC, S ".sync", "Sync", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                         \
  X(P##_BITS, S ".bits", "Bits", G, K_LIN, 1, 16, 16, "", "", -1, 0)                                                       \
  X(P##_WAVE, S ".wave", "Wave", G, K_ENUM, 0, 5, 1, "", "Morph|Sine|Triangle|Saw|Square|Pulse", P##_MODE, 1 << OSC_DCO)   \
  X(P##_SHAPE, S ".shape", "Shape", G, K_LIN, 0, 1, 0, "", "", P##_MODE, 1 << OSC_DCO)                                     \
  X(P##_HARM, S ".harm", "Harmonics", G, K_INT, 1, 64, 48, "", "", P##_MODE, 1 << OSC_WAVE)                                \
  X(P##_SLOPE, S ".slope", "Slope", G, K_LIN, 0, 3, 1, "", "", P##_MODE, (1 << OSC_WAVE) | (1 << OSC_PARTIALS))            \
  X(P##_BRIGHT, S ".bright", "Bright", G, K_LOG, 1, 64, 24, "", "", P##_MODE, 1 << OSC_WAVE)                               \
  X(P##_ODD, S ".odd", "Odd/even", G, K_LIN, 0, 1, 0.5f, "", "", P##_MODE, 1 << OSC_WAVE)                                  \
  X(P##_SEED, S ".seed", "Seed", G, K_INT, 0, 999, 1, "", "", P##_MODE, 1 << OSC_WAVE)                                     \
  X(P##_PARTS, S ".parts", "Partials", G, K_INT, 1, 48, 6, "", "", P##_MODE, 1 << OSC_PARTIALS)                            \
  X(P##_STRETCH, S ".stretch", "Stretch", G, K_LIN, 0, 0.01f, 0.0004f, "", "", P##_MODE, 1 << OSC_PARTIALS)                \
  X(P##_PDECAY, S ".pdecay", "Part decay", G, K_LOG, 0.01f, 60, 2, "s", "", P##_MODE, 1 << OSC_PARTIALS)                   \
  X(P##_DSLOPE, S ".dslope", "Decay slope", G, K_LIN, 0, 2, 0.5f, "", "", P##_MODE, 1 << OSC_PARTIALS)                     \
  X(P##_CSET, S ".cset", "Ratios", G, K_ENUM, 0, 3, 0, "", "Metallic|Cowbell|Primes|Fifths", P##_MODE, 1 << OSC_CLUSTER)   \
  X(P##_CCOUNT, S ".ccount", "Count", G, K_INT, 1, 6, 6, "", "", P##_MODE, 1 << OSC_CLUSTER)                               \
  X(P##_BETA, S ".beta", "Feedback", G, K_LIN, 0, 6, 0.5f, "", "", P##_MODE, 1 << OSC_FM)                                  \
  X(P##_PROG, S ".prog", "Program", G, K_INT, 0, 19, 0, "", "", P##_MODE, 1 << OSC_PROGRAM)                                \
  X(P##_X, S ".x", "X", G, K_LIN, 0, 1, 0.5f, "", "", P##_MODE, 1 << OSC_PROGRAM)                                          \
  X(P##_Y, S ".y", "Y", G, K_LIN, 0, 1, 0.5f, "", "", P##_MODE, 1 << OSC_PROGRAM)                                          \
  X(P##_XKEY, S ".xkey", "X from key", G, K_LIN, 0, 1, 0, "", "", P##_MODE, 1 << OSC_PROGRAM)                              \
  X(P##_GAMP, S ".gamp", "Amp walk", G, K_LIN, 0, 1, 0.1f, "", "", P##_MODE, 1 << OSC_GENDY)                               \
  X(P##_GDUR, S ".gdur", "Time walk", G, K_LIN, 0, 1, 0.1f, "", "", P##_MODE, 1 << OSC_GENDY)                              \
  X(P##_GRANGE, S ".grange", "Range", G, K_LIN, 0, 5, 1, "oct", "", P##_MODE, 1 << OSC_GENDY)                              \
  X(P##_SRC, S ".src", "Print", G, K_ENUM, 0, 4, 0, "", "Chord|Copy|Data|Haze|Metal", P##_MODE, 1 << OSC_SAMPLE)           \
  X(P##_INDEX, S ".index", "Index", G, K_INT, 0, 5, 0, "", "", P##_MODE, 1 << OSC_SAMPLE)                                  \
  X(P##_KEYPICK, S ".keypick", "Key picks", G, K_BOOL, 0, 1, 0, "", "", P##_MODE, 1 << OSC_SAMPLE)                         \
  X(P##_ROOT, S ".root", "Root", G, K_INT, 0, 127, 60, "", "", P##_MODE, 1 << OSC_SAMPLE)                                  \
  X(P##_TRACK, S ".track", "Track key", G, K_BOOL, 0, 1, 1, "", "", P##_MODE, 1 << OSC_SAMPLE)                             \
  X(P##_START, S ".start", "Start", G, K_LIN, 0, 1, 0, "", "", P##_MODE, 1 << OSC_SAMPLE)                                  \
  X(P##_LOOP, S ".loop", "Loop", G, K_BOOL, 0, 1, 0, "", "", P##_MODE, 1 << OSC_SAMPLE)                                    \
  X(P##_LSTART, S ".lstart", "Loop from", G, K_LIN, 0, 1, 0, "", "", P##_MODE, 1 << OSC_SAMPLE)                            \
  X(P##_LEND, S ".lend", "Loop to", G, K_LIN, 0, 1, 1, "", "", P##_MODE, 1 << OSC_SAMPLE)                                  \
  X(P##_REVERSE, S ".reverse", "Reverse", G, K_BOOL, 0, 1, 0, "", "", P##_MODE, 1 << OSC_SAMPLE)                           \
  X(P##_GRAIN, S ".grain", "Grains", G, K_BOOL, 0, 1, 0, "", "", P##_MODE, 1 << OSC_SAMPLE)                                \
  X(P##_GSIZE, S ".gsize", "Grain size", G, K_LIN, 0, 1, 0.4f, "", "", P##_MODE, 1 << OSC_SAMPLE)                          \
  X(P##_GDENS, S ".gdens", "Density", G, K_LIN, 0, 1, 0.5f, "", "", P##_MODE, 1 << OSC_SAMPLE)                             \
  X(P##_GBLUR, S ".gblur", "Blur", G, K_LIN, 0, 1, 0.45f, "", "", P##_MODE, 1 << OSC_SAMPLE)                               \
  X(P##_GMORPH, S ".gmorph", "Morph", G, K_LIN, 0, 1, 0, "", "", P##_MODE, 1 << OSC_SAMPLE)                                \
  X(P##_GSPREAD, S ".gspread", "Grain spread", G, K_LIN, 0, 1, 0.8f, "", "", P##_MODE, 1 << OSC_SAMPLE)

#define KR_NOISE(X, P, S, G)                                                                                                   \
  KR_SRC_COMMON(X, P, S, G, 0, 1)                                                                                             \
  X(P##_TYPE, S ".type", "Type", G, K_ENUM, 0, 6, 0, "", "White|Pink|Brown|LFSR|Henon|Crackle|Dust", -1, 0)                 \
  X(P##_CLOCK, S ".clock", "Clock", G, K_LOG, 10, 48000, 5000, "Hz", "", P##_TYPE, 1 << N_LFSR)                             \
  X(P##_CHAOS, S ".chaos", "Chaos", G, K_LIN, 0, 1, 0.6f, "", "", P##_TYPE, (1 << N_HENON) | (1 << N_CRACKLE))              \
  X(P##_DENSITY, S ".density", "Density", G, K_LOG, 0.1f, 400, 10, "/s", "", P##_TYPE, 1 << N_DUST)                        \
  X(P##_TILT, S ".tilt", "Tilt", G, K_LIN, -1, 1, 0, "", "", -1, 0)                                                        \
  X(P##_CRUSH, S ".crush", "Crush", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                      \
  X(P##_LEN, S ".len", "Length", G, K_LOG, 0, 8, 0, "s", "", -1, 0)                                                        \
  X(P##_FTYPE, S ".ftype", "Filter", G, K_ENUM, 0, 3, 0, "", "Off|LP|BP|HP", -1, 0)                                         \
  X(P##_FFREQ, S ".ffreq", "Freq", G, K_LOG, 20, 20000, 2000, "Hz", "", P##_FTYPE, 14)                                     \
  X(P##_FQ, S ".fq", "Q", G, K_LOG, 0.3f, 30, 0.707f, "", "", P##_FTYPE, 14)                                               \
  X(P##_FSLOPE, S ".fslope", "Slope", G, K_ENUM, 0, 1, 0, "", "12 dB|24 dB", P##_FTYPE, 10)

#define KR_ENV(X, P, S, G)                                                                                                     \
  X(P##_DELAY, S ".delay", "Delay", G, K_LOG, 0, 4, 0, "s", "", -1, 0)                                                     \
  X(P##_START, S ".start", "Start", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                      \
  X(P##_ATTACK, S ".attack", "Attack", G, K_LOG, 0, 10, 0.001f, "s", "", -1, 0)                                            \
  X(P##_ACURVE, S ".acurve", "Attack curve", G, K_ENUM, 0, 3, 0, "", "Linear|Exponential|Analog|Quadratic", -1, 0)         \
  X(P##_HOLD, S ".hold", "Hold", G, K_LOG, 0, 10, 0, "s", "", -1, 0)                                                       \
  X(P##_DECAY, S ".decay", "Decay", G, K_LOG, 0.001f, 60, 1, "s", "", -1, 0)                                               \
  X(P##_DCURVE, S ".dcurve", "Decay curve", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                              \
  X(P##_BREAK, S ".break", "Break level", G, K_LIN, 0, 1, 1, "", "", -1, 0)                                                \
  X(P##_BTIME, S ".btime", "Break time", G, K_LOG, 0.001f, 10, 0.1f, "s", "", -1, 0)                                       \
  X(P##_SUSTAIN, S ".sustain", "Sustain", G, K_LIN, 0, 1, 1, "", "", -1, 0)                                                \
  X(P##_RELEASE, S ".release", "Release", G, K_LOG, 0.001f, 60, 0.3f, "s", "", -1, 0)

#define KR_LFO(X, P, S, G)                                                                                                     \
  X(P##_SHAPE, S ".shape", "Shape", G, K_ENUM, 0, 7, 0, "", "Sine|Triangle|Square|Saw|Ramp|Sample-hold|Smooth|Chaos", -1, 0) \
  X(P##_RATE, S ".rate", "Rate", G, K_LOG, 0.01f, 50, 1, "Hz", "", -1, 0)                                                  \
  X(P##_SYNC, S ".sync", "Sync", G, K_ENUM, 0, 8, 0, "", "Free|4 bars|2 bars|1 bar|1/2|1/4|1/8|1/16|1/32", -1, 0)           \
  X(P##_PHASE, S ".phase", "Phase", G, K_LIN, 0, 1, 0, "", "", -1, 0)                                                      \
  X(P##_RETRIG, S ".retrig", "Per note", G, K_BOOL, 0, 1, 1, "", "", -1, 0)                                                \
  X(P##_FADE, S ".fade", "Fade in", G, K_LOG, 0, 10, 0, "s", "", -1, 0)

#define KR_PARAMS(X)                                                                                                           \
  X(PLAY_MODE, "play.mode", "Mode", G_PLAY, K_ENUM, 0, 4, 0, "", "Poly|Mono|Kit|Chord|Drone", -1, 0)                        \
  X(PLAY_TRIGGER, "play.trigger", "Trigger", G_PLAY, K_ENUM, 0, 1, 0, "", "Gated|One-shot", -1, 0)                          \
  X(PLAY_LENGTH, "play.length", "Length", G_PLAY, K_LOG, 0.001f, 30, 1, "s", "", PLAY_TRIGGER, 2)                           \
  X(PLAY_VOICES, "play.voices", "Voices", G_PLAY, K_INT, 1, 16, 16, "", "", -1, 0)                                          \
  X(PLAY_GLIDE, "play.glide", "Glide", G_PLAY, K_LOG, 0, 2, 0, "s", "", -1, 0)                                              \
  X(PLAY_LEGATO, "play.legato", "Legato", G_PLAY, K_BOOL, 0, 1, 1, "", "", -1, 0)                                           \
  X(PLAY_TUNE, "play.tune", "Tune", G_PLAY, K_INT, -24, 24, 0, "st", "", -1, 0)                                             \
  X(PLAY_FINE, "play.fine", "Fine", G_PLAY, K_LIN, -100, 100, 0, "ct", "", -1, 0)                                           \
  X(PLAY_BEND, "play.bend", "Bend range", G_PLAY, K_INT, 0, 24, 2, "st", "", -1, 0)                                         \
  X(PLAY_CSPREAD, "play.cspread", "Chord spread", G_PLAY, K_LIN, 0, 1, 0, "", "", PLAY_MODE, 1 << PM_CHORD)                 \
  KR_OSC(X, OSC1, "osc1", G_OSC1, 1)                                                                                          \
  KR_OSC(X, OSC2, "osc2", G_OSC2, 0)                                                                                          \
  KR_NOISE(X, NOISE1, "noise1", G_NOISE1)                                                                                     \
  KR_NOISE(X, NOISE2, "noise2", G_NOISE2)                                                                                     \
  X(CLICK_ON, "click.on", "On", G_CLICK, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                    \
  X(CLICK_MODE, "click.mode", "Mode", G_CLICK, K_ENUM, 0, 4, 0, "", "Impulse|Pulse|Mallet|Knock|Burst", -1, 0)              \
  X(CLICK_LEVEL, "click.level", "Level", G_CLICK, K_LIN, 0, 4, 0.5f, "", "", -1, 0)                                         \
  X(CLICK_ROUTE, "click.route", "Into", G_CLICK, K_ENUM, 0, 2, 1, "", "Resonator|Filter|Amp", CLICK_MODE, 7)                \
  X(CLICK_PAN, "click.pan", "Pan", G_CLICK, K_LIN, -1, 1, 0, "", "", CLICK_MODE, 7)                                         \
  X(CLICK_TONE, "click.tone", "Tone", G_CLICK, K_LOG, 20, 20000, 1900, "Hz", "", CLICK_MODE, 5)                             \
  X(CLICK_TONEKEY, "click.tonekey", "Tone from key", G_CLICK, K_LIN, 0, 4, 0, "x", "", CLICK_MODE, 5)                       \
  X(CLICK_Q, "click.q", "Q", G_CLICK, K_LOG, 0.3f, 30, 9, "", "", CLICK_MODE, 1)                                            \
  X(CLICK_DECAY, "click.decay", "Decay", G_CLICK, K_LOG, 0.0002f, 4, 0.02f, "s", "", CLICK_MODE, 26)                        \
  X(CLICK_HARD, "click.hard", "Hardness", G_CLICK, K_LIN, 0, 1, 0.5f, "", "", CLICK_MODE, (1 << C_MALLET) | (1 << C_BURST))                    \
  X(CLICK_SURFACE, "click.surface", "Surface", G_CLICK, K_LIN, 0, 1, 0.2f, "", "", CLICK_MODE, 1 << C_MALLET)               \
  X(CLICK_KDEPTH, "click.kdepth", "Depth", G_CLICK, K_LIN, 0, 2, 0.3f, "", "", CLICK_MODE, 1 << C_KNOCK)                    \
  X(CLICK_KRATIO, "click.kratio", "Ratio", G_CLICK, K_LOG, 0.5f, 8, 3.5f, "x", "", CLICK_MODE, 1 << C_KNOCK)                \
  X(CLICK_KSWEEP, "click.ksweep", "Sweep", G_CLICK, K_LIN, 0, 1, 1, "", "", CLICK_MODE, 1 << C_KNOCK)                       \
  X(CLICK_COUNT, "click.count", "Strikes", G_CLICK, K_INT, 1, 8, 3, "", "", CLICK_MODE, 1 << C_BURST)                       \
  X(CLICK_SPACING, "click.spacing", "Spacing", G_CLICK, K_LOG, 0.001f, 0.25f, 0.0115f, "s", "", CLICK_MODE, 1 << C_BURST)   \
  X(CLICK_RAMP, "click.ramp", "Ramp", G_CLICK, K_LIN, 0, 1, 0.5f, "", "", CLICK_MODE, 1 << C_BURST)                         \
  X(CLICK_SPREAD, "click.spread", "Spread", G_CLICK, K_LIN, 0, 1, 0, "", "", CLICK_MODE, 1 << C_BURST)                      \
  X(CLICK_TAIL, "click.tail", "Last decay", G_CLICK, K_LOG, 0.001f, 60, 0.35f, "s", "", CLICK_MODE, 1 << C_BURST)           \
  X(RES_ON, "res.on", "On", G_RES, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                          \
  X(RES_MODE, "res.mode", "Mode", G_RES, K_ENUM, 0, 2, 0, "", "Modal|Comb|Pinged", -1, 0)                                   \
  X(RES_PITCH, "res.pitch", "Pitch", G_RES, K_ENUM, 0, 1, 0, "", "Key|Fixed", -1, 0)                                        \
  X(RES_RATIO, "res.ratio", "Ratio", G_RES, K_LOG, 0.0625f, 16, 1, "x", "", RES_PITCH, 1)                                   \
  X(RES_SEMI, "res.semi", "Semi", G_RES, K_INT, -48, 48, 0, "st", "", -1, 0)                                                \
  X(RES_HZ, "res.hz", "Freq", G_RES, K_LOG, 10, 8000, 110, "Hz", "", RES_PITCH, 2)                                          \
  X(RES_LEVEL, "res.level", "Level", G_RES, K_LIN, 0, 4, 1, "", "", -1, 0)                                                  \
  X(RES_DRY, "res.dry", "Dry", G_RES, K_LIN, 0, 1, 0, "", "", -1, 0)                                                        \
  X(RES_DECAY, "res.decay", "Decay", G_RES, K_LOG, 0.05f, 30, 2, "s", "", RES_MODE, 1 << RM_MODAL)                          \
  X(RES_DAMP, "res.damp", "Damp", G_RES, K_LIN, 0, 1, 0.62f, "", "", RES_MODE, 1 << RM_MODAL)                               \
  X(RES_TIMBRE, "res.timbre", "Timbre", G_RES, K_LIN, 0, 1, 0.32f, "", "", RES_MODE, 1 << RM_MODAL)                         \
  X(RES_STRUCT, "res.struct", "Structure", G_RES, K_LIN, 0, 1, 0.18f, "", "", RES_MODE, 1 << RM_MODAL)                      \
  X(RES_MODES, "res.modes", "Modes", G_RES, K_INT, 1, 12, 12, "", "", RES_MODE, 1 << RM_MODAL)                              \
  X(RES_BEND, "res.bend", "Bend", G_RES, K_LIN, -8, 8, 0, "oct", "", RES_MODE, (1 << RM_MODAL) | (1 << RM_COMB))            \
  X(RES_BENDT, "res.bendt", "Bend time", G_RES, K_LOG, 0.001f, 2, 0.06f, "s", "", RES_MODE, (1 << RM_MODAL) | (1 << RM_COMB)) \
  X(RES_LINES, "res.lines", "Lines", G_RES, K_INT, 1, 3, 1, "", "", RES_MODE, 1 << RM_COMB)                                 \
  X(RES_R2, "res.r2", "Ratio 2", G_RES, K_LOG, 0.1f, 10, 1.594f, "x", "", RES_MODE, 1 << RM_COMB)                           \
  X(RES_R3, "res.r3", "Ratio 3", G_RES, K_LOG, 0.1f, 10, 2.136f, "x", "", RES_MODE, 1 << RM_COMB)                           \
  X(RES_FB, "res.fb", "Feedback", G_RES, K_LIN, 0, 0.999f, 0.9f, "", "", RES_MODE, 1 << RM_COMB)                            \
  X(RES_LOOPF, "res.loopf", "Loop filter", G_RES, K_LOG, 100, 20000, 3200, "Hz", "", RES_MODE, 1 << RM_COMB)                \
  X(RES_LOOPS, "res.loops", "Loop slope", G_RES, K_ENUM, 0, 1, 1, "", "6 dB|12 dB", RES_MODE, 1 << RM_COMB)                 \
  X(RES_CUT, "res.cut", "Cut after", G_RES, K_LOG, 0, 30, 0, "s", "", RES_MODE, 1 << RM_COMB)                               \
  X(RES_PRE, "res.pre", "Pre-delay", G_RES, K_LOG, 0, 0.08f, 0, "s", "", RES_MODE, 1 << RM_COMB)                            \
  X(RES_TONE, "res.tone", "Tone", G_RES, K_LIN, -1, 1, 0, "", "", RES_MODE, 1 << RM_COMB)                                   \
  X(RES_RES, "res.res", "Resonance", G_RES, K_LIN, 0, 0.99f, 0.6f, "", "", RES_MODE, 1 << RM_PINGED)                        \
  X(RES_F2, "res.f2", "Filter 2", G_RES, K_LOG, 0.125f, 8, 2, "x", "", RES_MODE, 1 << RM_PINGED)                            \
  X(RES_WHICH, "res.which", "Ping", G_RES, K_ENUM, 0, 2, 0, "", "Filter 1|Filter 2|Both", RES_MODE, 1 << RM_PINGED)         \
  X(RES_BLEND1, "res.blend1", "Blend 1", G_RES, K_LIN, 0, 1, 0, "", "", RES_MODE, 1 << RM_PINGED)                           \
  X(RES_BLEND2, "res.blend2", "Blend 2", G_RES, K_LIN, 0, 1, 0, "", "", RES_MODE, 1 << RM_PINGED)                           \
  X(RES_DROP1, "res.drop1", "Drop 1", G_RES, K_LIN, 0, 5, 0, "oct", "", RES_MODE, 1 << RM_PINGED)                           \
  X(RES_DROP2, "res.drop2", "Drop 2", G_RES, K_LIN, 0, 5, 0, "oct", "", RES_MODE, 1 << RM_PINGED)                           \
  X(RES_DTIME, "res.dtime", "Drop time", G_RES, K_LOG, 0.003f, 3, 0.3f, "s", "", RES_MODE, 1 << RM_PINGED)                  \
  X(FILTER_ON, "filter.on", "On", G_FILTER, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                 \
  X(FILTER_TYPE, "filter.type", "Type", G_FILTER, K_ENUM, 0, 2, 1, "", "Clean|Analog|Low-pass gate", -1, 0)                 \
  X(FILTER_MODE, "filter.mode", "Mode", G_FILTER, K_ENUM, 0, 6, 0, "", "LP|BP|HP|Notch|Peak|Low shelf|High shelf", FILTER_TYPE, 3) \
  X(FILTER_SLOPE, "filter.slope", "Slope", G_FILTER, K_ENUM, 0, 1, 0, "", "12 dB|24 dB", FILTER_TYPE, 3)                    \
  X(FILTER_FREQ, "filter.freq", "Freq", G_FILTER, K_LOG, 20, 20000, 8000, "Hz", "", -1, 0)                                  \
  X(FILTER_RES, "filter.res", "Resonance", G_FILTER, K_LIN, 0, 1, 0.2f, "", "", FILTER_TYPE, 6)                             \
  X(FILTER_Q, "filter.q", "Q", G_FILTER, K_LOG, 0.1f, 40, 0.707f, "", "", FILTER_TYPE, 1)                                   \
  X(FILTER_GAIN, "filter.gain", "Gain", G_FILTER, K_LIN, -24, 24, 0, "dB", "", -1, 0) \
  X(FILTER_KEY, "filter.key", "Key track", G_FILTER, K_LIN, 0, 1, 0, "", "", -1, 0)                                         \
  X(FILTER_ENV, "filter.env", "Env (MOD 1)", G_FILTER, K_LIN, -10, 10, 0, "oct", "", -1, 0)                                 \
  X(FILTER_VEL, "filter.vel", "Velocity", G_FILTER, K_LIN, -4, 4, 0, "oct", "", -1, 0)                                      \
  X(FILTER_RAND, "filter.rand", "Random", G_FILTER, K_LIN, 0, 4, 0, "oct", "", -1, 0)                                       \
  X(FILTER_LPG, "filter.lpg", "Gate decay", G_FILTER, K_LOG, 0.005f, 20, 0.8f, "s", "", FILTER_TYPE, 1 << F_LPG)            \
  X(DRIVE_ON, "drive.on", "On", G_DRIVE, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                    \
  X(DRIVE_SHAPE, "drive.shape", "Shape", G_DRIVE, K_ENUM, 0, 4, 0, "", "Tanh|Asymmetric|Fold|Clip|Transformer", -1, 0)      \
  X(DRIVE_POS, "drive.pos", "Position", G_DRIVE, K_ENUM, 0, 1, 0, "", "After filter|Before filter", -1, 0)                  \
  X(DRIVE_AMT, "drive.amount", "Drive", G_DRIVE, K_LIN, 0, 1, 0.3f, "", "", -1, 0)                                          \
  X(DRIVE_HARD, "drive.hard", "Hardness", G_DRIVE, K_LIN, 0, 1, 0, "", "", -1, 0)                                           \
  X(DRIVE_BIAS, "drive.bias", "Bias", G_DRIVE, K_LIN, -1, 1, 0, "", "", -1, 0)                                              \
  X(DRIVE_MIX, "drive.mix", "Mix", G_DRIVE, K_LIN, 0, 1, 1, "", "", -1, 0)                                                  \
  X(DRIVE_OUT, "drive.out", "Output", G_DRIVE, K_LIN, -24, 24, 0, "dB", "", -1, 0)                                          \
  X(DRIVE_BITS, "drive.bits", "Bits", G_DRIVE, K_LIN, 1, 16, 16, "", "", -1, 0)                                             \
  X(DRIVE_RATE, "drive.rate", "Rate", G_DRIVE, K_LOG, 200, 48000, 48000, "Hz", "", -1, 0)                                   \
  X(EQ_ON, "eq.on", "On", G_EQ, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                             \
  X(EQ_HP, "eq.hp", "High-pass", G_EQ, K_LOG, 10, 4000, 10, "Hz", "", -1, 0)                                                \
  X(EQ_HPS, "eq.hps", "HP slope", G_EQ, K_ENUM, 0, 1, 0, "", "12 dB|24 dB", -1, 0)                                          \
  X(EQ_LOWF, "eq.lowf", "Low freq", G_EQ, K_LOG, 20, 1000, 110, "Hz", "", -1, 0)                                            \
  X(EQ_LOWG, "eq.lowg", "Low", G_EQ, K_LIN, -18, 18, 0, "dB", "", -1, 0)                                                    \
  X(EQ_P1F, "eq.p1f", "Peak 1 freq", G_EQ, K_LOG, 20, 20000, 120, "Hz", "", -1, 0)                                          \
  X(EQ_P1G, "eq.p1g", "Peak 1", G_EQ, K_LIN, -18, 18, 0, "dB", "", -1, 0)                                                   \
  X(EQ_P1Q, "eq.p1q", "Peak 1 Q", G_EQ, K_LOG, 0.1f, 10, 0.8f, "", "", -1, 0)                                               \
  X(EQ_P2F, "eq.p2f", "Peak 2 freq", G_EQ, K_LOG, 20, 20000, 1000, "Hz", "", -1, 0)                                         \
  X(EQ_P2G, "eq.p2g", "Peak 2", G_EQ, K_LIN, -18, 18, 0, "dB", "", -1, 0)                                                   \
  X(EQ_P2Q, "eq.p2q", "Peak 2 Q", G_EQ, K_LOG, 0.1f, 10, 0.8f, "", "", -1, 0)                                               \
  X(EQ_HIGHF, "eq.highf", "High freq", G_EQ, K_LOG, 500, 16000, 2800, "Hz", "", -1, 0)                                      \
  X(EQ_HIGHG, "eq.highg", "High", G_EQ, K_LIN, -18, 18, 0, "dB", "", -1, 0)                                                 \
  X(EQ_LP, "eq.lp", "Low-pass", G_EQ, K_LOG, 200, 20000, 20000, "Hz", "", -1, 0)                                            \
  KR_ENV(X, AMP, "amp", G_AMP)                                                                                                \
  X(AMP_VEL, "amp.vel", "Velocity", G_AMP, K_LIN, 0, 1, 1, "", "", -1, 0)                                                   \
  X(AMP_LEVEL, "amp.level", "Level", G_AMP, K_LIN, -60, 24, 0, "dB", "", -1, 0)                                             \
  X(LOOP_ON, "loop.on", "On", G_LOOP, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                       \
  X(LOOP_FREQ, "loop.freq", "Freq", G_LOOP, K_LOG, 30, 6000, 440, "Hz", "", -1, 0)                                          \
  X(LOOP_KEY, "loop.key", "From key", G_LOOP, K_BOOL, 0, 1, 1, "", "", -1, 0)                                               \
  X(LOOP_Q, "loop.q", "Q", G_LOOP, K_LOG, 0.5f, 30, 6, "", "", -1, 0)                                                       \
  X(LOOP_GAIN, "loop.gain", "Feed", G_LOOP, K_LIN, 0, 1, 0.75f, "", "", -1, 0)                                              \
  X(LOOP_OPEN, "loop.open", "Open for", G_LOOP, K_LOG, 0, 30, 0, "s", "", -1, 0)                                            \
  X(LOOP_DIP, "loop.dip", "Duck", G_LOOP, K_LIN, 0, 1, 0.74f, "", "", -1, 0)                                                \
  X(PITCH_DEPTH, "pitch.depth", "Sweep", G_PITCH, K_LIN, -48, 96, 0, "st", "", -1, 0)                                       \
  X(PITCH_TIME, "pitch.time", "Time", G_PITCH, K_LOG, 0.001f, 30, 0.05f, "s", "", -1, 0)                                    \
  X(PITCH_CURVE, "pitch.curve", "Curve", G_PITCH, K_ENUM, 0, 2, 0, "", "Shaped|Exponential|Linear Hz", -1, 0)               \
  X(PITCH_SHAPE, "pitch.shape", "Shape", G_PITCH, K_LIN, 0, 1, 0.5f, "", "", PITCH_CURVE, 1)                                \
  X(PITCH_KNEE, "pitch.knee", "Knee", G_PITCH, K_LIN, 0, 1, 0, "", "", PITCH_CURVE, 1)                                      \
  X(PITCH_HOLD, "pitch.hold", "Hold", G_PITCH, K_LOG, 0, 2, 0, "s", "", -1, 0)                                              \
  X(PITCH_DIR, "pitch.dir", "Direction", G_PITCH, K_ENUM, 0, 1, 0, "", "From|To", -1, 0)                                    \
  X(PITCH_DRIFT, "pitch.drift", "Drift", G_PITCH, K_LIN, -12, 12, 0, "st", "", -1, 0)                                       \
  X(PITCH_DRIFTT, "pitch.driftt", "Drift time", G_PITCH, K_LOG, 0.03f, 4, 0.225f, "s", "", -1, 0)                           \
  X(PITCH_BOUNCE, "pitch.bounce", "Bounce", G_PITCH, K_LIN, 0, 1, 0, "", "", -1, 0)                                         \
  X(PITCH_VEL, "pitch.vel", "Velocity", G_PITCH, K_LIN, 0, 1, 0, "", "", -1, 0)                                             \
  KR_ENV(X, MOD1, "mod1", G_MOD1)                                                                                             \
  KR_ENV(X, MOD2, "mod2", G_MOD2)                                                                                             \
  KR_LFO(X, LFO1, "lfo1", G_LFO1)                                                                                             \
  KR_LFO(X, LFO2, "lfo2", G_LFO2)                                                                                             \
  X(PAT_ON, "pat.on", "On", G_PAT, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                          \
  X(PAT_STEPS, "pat.steps", "Steps", G_PAT, K_INT, 1, 32, 8, "", "", -1, 0)                                                 \
  X(PAT_SPAN, "pat.span", "Step", G_PAT, K_ENUM, 0, 2, 0, "", "Seconds|Tempo|Length", -1, 0)                                \
  X(PAT_TIME, "pat.time", "Step time", G_PAT, K_LOG, 0.0005f, 4, 0.125f, "s", "", PAT_SPAN, 1)                              \
  X(PAT_DIV, "pat.div", "Division", G_PAT, K_ENUM, 0, 6, 3, "", "1/2|1/4|1/8|1/16|1/32|1/8T|1/16T", PAT_SPAN, 2)             \
  X(PAT_JITTER, "pat.jitter", "Jitter", G_PAT, K_INT, 0, 3, 0, "", "", -1, 0)                                               \
  X(PAT_LOOP, "pat.loop", "Loop", G_PAT, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                    \
  X(PAT_SMOOTH, "pat.smooth", "Smooth", G_PAT, K_LOG, 0.0001f, 0.5f, 0.002f, "s", "", -1, 0)                                \
  X(PAT_GATE, "pat.gate", "Gate lane", G_PAT, K_BOOL, 0, 1, 1, "", "", -1, 0)                                               \
  X(PAT_PITCHON, "pat.pitch", "Pitch lane", G_PAT, K_BOOL, 0, 1, 0, "", "", -1, 0)                                          \
  X(PAT_PANON, "pat.pan", "Pan lane", G_PAT, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                \
  X(PAT_STRIKE, "pat.strike", "Strike", G_PAT, K_BOOL, 0, 1, 0, "", "", -1, 0)                                              \
  X(PAT_DUTY, "pat.duty", "Duty", G_PAT, K_LIN, 0.02f, 1, 1, "", "", -1, 0)                                                 \
  X(MACRO1, "macro1", "Macro 1", G_MACRO, K_LIN, 0, 1, 0, "", "", -1, 0)                                                    \
  X(MACRO2, "macro2", "Macro 2", G_MACRO, K_LIN, 0, 1, 0, "", "", -1, 0)                                                    \
  X(MACRO3, "macro3", "Macro 3", G_MACRO, K_LIN, 0, 1, 0, "", "", -1, 0)                                                    \
  X(MACRO4, "macro4", "Macro 4", G_MACRO, K_LIN, 0, 1, 0, "", "", -1, 0)                                                    \
  X(OUT_PAN, "out.pan", "Pan", G_OUT, K_LIN, -1, 1, 0, "", "", -1, 0)                                                       \
  X(OUT_WIDTH, "out.width", "Width", G_OUT, K_LIN, 0, 1, 1, "", "", -1, 0)                                                  \
  X(OUT_DRY, "out.dry", "Dry", G_OUT, K_LIN, 0, 1, 1, "", "", -1, 0)                                                        \
  X(OUT_ECHO, "out.echo", "Echo send", G_OUT, K_LIN, 0, 1.5f, 0, "", "", -1, 0)                                             \
  X(OUT_SPACE, "out.space", "Space send", G_OUT, K_LIN, 0, 1.5f, 0, "", "", -1, 0)                                          \
  X(OUT_SPRING, "out.spring", "Spring send", G_OUT, K_LIN, 0, 1.5f, 0, "", "", -1, 0)                                        \
  X(OUT_CHAR, "out.char", "Character", G_OUT, K_LIN, 0, 1, 0, "", "", -1, 0)                                                \
  X(OUT_BUS, "out.bus", "Drum bus", G_OUT, K_BOOL, 0, 1, 0, "", "", -1, 0)                                                  \
  X(OUT_CHOKE, "out.choke", "Choke group", G_OUT, K_INT, 0, 8, 0, "", "", -1, 0)                                            \
  X(OUT_DUCK, "out.duck", "Duck", G_OUT, K_ENUM, 0, 2, 0, "", "None|Ducks others|Is ducked", -1, 0)                         \
  X(ENS_AMT, "ens.amount", "Amount", G_ENS, K_LIN, 0, 1, 0, "", "", -1, 0)                                                  \
  X(ENS_TIME, "ens.time", "Time", G_ENS, K_LOG, 0.001f, 0.04f, 0.0035f, "s", "", -1, 0)                                     \
  X(ENS_RATE, "ens.rate", "Rate", G_ENS, K_LOG, 0.02f, 5, 0.55f, "Hz", "", -1, 0)                                           \
  X(ENS_DEPTH, "ens.depth", "Depth", G_ENS, K_LIN, 0, 1, 0.34f, "", "", -1, 0)                                              \
  X(ENS_SPREAD, "ens.spread", "Spread", G_ENS, K_LIN, 0, 1, 0.6f, "", "", -1, 0)                                            \
  X(ECHO_MODE, "echo.mode", "Mode", G_ECHO, K_ENUM, 0, 1, 0, "", "Tape|Ping-pong", -1, 0)                                   \
  X(ECHO_SYNC, "echo.sync", "Sync", G_ECHO, K_BOOL, 0, 1, 1, "", "", -1, 0)                                                 \
  X(ECHO_BEATS, "echo.beats", "Time", G_ECHO, K_LOG, 0.0625f, 4, 0.75f, "beats", "", ECHO_SYNC, 2)                          \
  X(ECHO_MS, "echo.ms", "Time", G_ECHO, K_LOG, 0.01f, 2.4f, 0.36f, "s", "", ECHO_SYNC, 1)                                   \
  X(ECHO_FB, "echo.fb", "Feedback", G_ECHO, K_LIN, 0, 1.3f, 0.62f, "", "", -1, 0)                                           \
  X(ECHO_WOW, "echo.wow", "Wow", G_ECHO, K_LIN, 0, 1, 0.22f, "", "", -1, 0)                                                 \
  X(ECHO_FLUTTER, "echo.flutter", "Flutter", G_ECHO, K_LIN, 0, 1, 0.28f, "", "", -1, 0)                                     \
  X(ECHO_LP, "echo.lp", "Low-pass", G_ECHO, K_LOG, 400, 18000, 4300, "Hz", "", -1, 0)                                       \
  X(ECHO_HP, "echo.hp", "High-pass", G_ECHO, K_LOG, 20, 2000, 190, "Hz", "", -1, 0)                                         \
  X(ECHO_SAT, "echo.sat", "Saturation", G_ECHO, K_LIN, 0, 1, 0.5f, "", "", -1, 0)                                           \
  X(ECHO_TONE, "echo.tone", "Return tone", G_ECHO, K_LOG, 400, 20000, 6500, "Hz", "", -1, 0)                                \
  X(ECHO_ENS, "echo.ens", "Ensemble", G_ECHO, K_LIN, 0, 1, 0, "", "", ECHO_MODE, 2)                                         \
  X(ECHO_SPACE, "echo.space", "Into space", G_ECHO, K_LIN, 0, 1.5f, 0.35f, "", "", -1, 0)                                   \
  X(ECHO_RET, "echo.ret", "Return", G_ECHO, K_LIN, 0, 2, 1.35f, "", "", -1, 0)                                              \
  X(SPACE_MODE, "space.mode", "Mode", G_SPACE, K_ENUM, 0, 4, 1, "", "Spring|Hall|Industrial|Room|FDN", -1, 0)               \
  X(SPACE_SIZE, "space.size", "Size", G_SPACE, K_LIN, 0, 1, 0.5f, "", "", -1, 0)                                            \
  X(SPACE_DECAY, "space.decay", "Decay", G_SPACE, K_LIN, 0, 1, 0.62f, "", "", SPACE_MODE, 1 << SP_FDN)                      \
  X(SPACE_DAMP, "space.damp", "Damp", G_SPACE, K_LIN, 0, 1, 0.68f, "", "", SPACE_MODE, 1 << SP_FDN)                         \
  X(SPACE_EQ, "space.eq", "Tilt", G_SPACE, K_LIN, -1, 1, -0.55f, "", "", SPACE_MODE, 1 << SP_FDN)                           \
  X(SPACE_PRE, "space.pre", "Pre-delay", G_SPACE, K_LOG, 0, 0.3f, 0, "s", "", -1, 0)                                        \
  X(SPACE_HP, "space.hp", "High-pass", G_SPACE, K_LOG, 10, 2000, 10, "Hz", "", -1, 0)                                       \
  X(SPACE_LP, "space.lp", "Low-pass", G_SPACE, K_LOG, 500, 20000, 20000, "Hz", "", -1, 0)                                   \
  X(SPACE_RET, "space.ret", "Return", G_SPACE, K_LIN, 0, 2, 0.5f, "", "", -1, 0)                                            \
  X(SPACE_SEED, "space.seed", "Seed", G_SPACE, K_INT, 0, 9999, 7, "", "", SPACE_MODE, 7)                                    \
  X(SPRING_RET, "spring.ret", "Return", G_SPRING, K_LIN, 0, 2, 0.45f, "", "", -1, 0)                                        \
  X(SPRING_HP, "spring.hp", "High-pass", G_SPRING, K_LOG, 10, 2000, 320, "Hz", "", -1, 0)                                   \
  X(SPRING_LEN, "spring.len", "Length", G_SPRING, K_LOG, 0.2f, 6, 1.5f, "s", "", -1, 0)                                     \
  X(SPRING_SEED, "spring.seed", "Seed", G_SPRING, K_INT, 0, 9999, 7, "", "", -1, 0)                                         \
  X(CHAR_DRIVE, "char.drive", "Drive", G_CHAR, K_LIN, 0, 1, 0.5f, "", "", -1, 0)                                            \
  X(CHAR_TONE, "char.tone", "Tone", G_CHAR, K_LOG, 200, 16000, 1800, "Hz", "", -1, 0)                                       \
  X(CHAR_IN, "char.in", "Input", G_CHAR, K_LIN, 0, 4, 1, "", "", -1, 0)                                                     \
  X(CHAR_LEVEL, "char.level", "Output", G_CHAR, K_LIN, 0, 2, 0.16f, "", "", -1, 0)                                          \
  X(CHAR_SPACE, "char.space", "Into space", G_CHAR, K_LIN, 0, 1, 0.15f, "", "", -1, 0)                                      \
  X(CHAR_ECHO, "char.echo", "Into echo", G_CHAR, K_LIN, 0, 1, 0, "", "", -1, 0)                                             \
  X(BUS_AMT, "bus.amount", "Drive", G_BUS, K_LIN, 0, 1, 0.12f, "", "", -1, 0)                                               \
  X(BUS_BIAS, "bus.bias", "Weight", G_BUS, K_LIN, 0, 0.25f, 0.0625f, "", "", -1, 0)                                          \
  X(BUS_TONE, "bus.tone", "Tone", G_BUS, K_LOG, 1000, 20000, 6000, "Hz", "", -1, 0)                                         \
  X(BUS_HP, "bus.hp", "High-pass", G_BUS, K_LOG, 10, 200, 20, "Hz", "", -1, 0)                                              \
  X(MASTER_ON, "master.on", "On", G_MASTER, K_BOOL, 0, 1, 1, "", "", -1, 0)                                                 \
  X(MASTER_HP, "master.hp", "High-pass", G_MASTER, K_LOG, 10, 200, 28, "Hz", "", -1, 0)                                     \
  X(MASTER_LOW, "master.low", "60 Hz", G_MASTER, K_LIN, -12, 12, 0, "dB", "", -1, 0)                                        \
  X(MASTER_HIGH, "master.high", "12 kHz", G_MASTER, K_LIN, -12, 12, 1.5f, "dB", "", -1, 0)                                  \
  X(MASTER_GLUE, "master.glue", "Glue", G_MASTER, K_LIN, 0, 1, 0.3f, "", "", -1, 0)                                         \
  X(MASTER_DRIVE, "master.drive", "Drive", G_MASTER, K_LIN, 0, 1, 0.3f, "", "", -1, 0)                                      \
  X(MASTER_LP, "master.lp", "Darkness", G_MASTER, K_LOG, 1000, 20000, 15000, "Hz", "", -1, 0)                               \
  X(MASTER_CRUSH, "master.crush", "Crush", G_MASTER, K_LIN, 0, 1, 0, "", "", -1, 0)                                         \
  X(MASTER_CEIL, "master.ceiling", "Ceiling", G_MASTER, K_LIN, -12, 0, -2.5f, "dB", "", -1, 0)                              \
  X(MASTER_DUCK, "master.duck", "Duck depth", G_MASTER, K_LIN, 0, 1, 0.5f, "", "", -1, 0)                                   \
  X(MASTER_DUCKR, "master.duckr", "Duck release", G_MASTER, K_LOG, 0.01f, 2, 0.4f, "s", "", -1, 0)                          \
  X(MASTER_SPLIT, "master.split", "Low split", G_MASTER, K_BOOL, 0, 1, 0, "", "", -1, 0)                                    \
  X(MASTER_VOL, "master.vol", "Volume", G_MASTER, K_LIN, -60, 12, 0, "dB", "", -1, 0)                                       \
  X(FLOOR_CRACKLE, "floor.crackle", "Crackle", G_FLOOR, K_LIN, 0, 1, 0, "", "", -1, 0)                                      \
  X(FLOOR_HISS, "floor.hiss", "Hiss", G_FLOOR, K_LIN, 0, 1, 0, "", "", -1, 0)                                               \
  X(FLOOR_FIELD, "floor.field", "Field", G_FLOOR, K_LIN, 0, 1, 0, "", "", -1, 0)

// the parameter ids: kp::OSC1_LEVEL and so on (kp::NUM is the count)
namespace kp {
#define KR_ENUM_ENTRY(e, id, label, g, kind, mn, mx, def, unit, labels, vp, vm) e,
enum Id : int { KR_PARAMS(KR_ENUM_ENTRY) NUM };
#undef KR_ENUM_ENTRY
// the same parameter of another oscillator, noise, envelope or LFO
inline constexpr int osc(int i, int p) { return i == 0 ? p : p + (OSC2_ON - OSC1_ON); }
inline constexpr int noise(int i, int p) { return i == 0 ? p : p + (NOISE2_ON - NOISE1_ON); }
inline constexpr int mod(int i, int p) { return i == 0 ? p : p + (MOD2_DELAY - MOD1_DELAY); }
inline constexpr int lfo(int i, int p) { return i == 0 ? p : p + (LFO2_SHAPE - LFO1_SHAPE); }
}  // namespace kp
constexpr int NUM_PARAMS = kp::NUM;

struct ParamInfo {
  const char* id; const char* label; int group; int kind; float min, max, def; const char* unit; const char* labels; int visParam; uint32_t visMask;
  float clamp(float v) const {
    if (!(v == v)) v = def;
    if (v < min) v = min; else if (v > max) v = max;
    if (kind == K_INT || kind == K_ENUM || kind == K_BOOL) v = std::floor(v + 0.5f);
    return v;
  }
  // 0..1 position (log parameters geometric; those starting at 0 use a square law so that small values are reachable)
  double toNorm(double v) const {
    if (max <= min) return 0;
    if (kind == K_LOG) {
      if (min > 0) return std::log(std::max((double)min, v) / min) / std::log((double)max / min);
      return std::sqrt(std::max(0.0, (v - min) / (max - min)));
    }
    return (v - min) / (max - min);
  }
  double fromNorm(double t) const {
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    if (kind == K_LOG) { if (min > 0) return min * std::pow((double)max / min, t); return min + (max - min) * t * t; }
    return min + (max - min) * t;
  }
  bool discrete() const { return kind == K_INT || kind == K_ENUM || kind == K_BOOL; }
};

namespace kp {
inline const ParamInfo* table() {
#define KR_INFO_ENTRY(e, id, label, g, kind, mn, mx, def, unit, labels, vp, vm) \
  {id, label, g, kind, (float)(mn), (float)(mx), (float)(def), unit, labels, (int)(vp), (uint32_t)(vm)},
  static const ParamInfo T[NUM] = {KR_PARAMS(KR_INFO_ENTRY)};
#undef KR_INFO_ENTRY
  return T;
}
}  // namespace kp
inline const ParamInfo& param(int i) { return kp::table()[i]; }
inline int paramIndex(const std::string& id) {
  for (int i = 0; i < NUM_PARAMS; i++) if (id == param(i).id) return i;
  return -1;
}
inline int choiceCount(const ParamInfo& p) {
  if (p.kind == K_BOOL) return 2;
  if (p.kind != K_ENUM) return 0;
  int n = 1; for (const char* c = p.labels; *c; c++) if (*c == '|') n++;
  return n;
}
inline std::string choiceLabel(const ParamInfo& p, int i) {
  if (p.kind == K_BOOL) return i ? "On" : "Off";
  std::string s(p.labels); int k = 0; size_t a = 0;
  for (size_t j = 0; j <= s.size(); j++) if (j == s.size() || s[j] == '|') { if (k == i) return s.substr(a, j - a); k++; a = j + 1; }
  return std::to_string(i);
}
// does parameter i matter, given the values v? Its own "shown when" condition, and what the rest of the patch makes of
// it: a control that cannot change the sound as the patch is set up is not shown (it appears once it would). The
// editor shows what this allows, and tests/knobs.cpp checks that what it shows works.
inline bool paramShown(int i, const float* v) {
  using namespace kp;
  const ParamInfo& p = param(i);
  auto I = [&](int k) { return (int)v[k]; };
  auto on = [&](int k) { return v[k] > 0.5f; };
  // oscillators: what each mode, print and setting uses
  for (int o = 0; o < 2; o++) {
    const int b = osc(o, OSC1_ON) - OSC1_ON, r = i - b;
    if (r < OSC1_ON || r > OSC1_GSPREAD || param(i).group != param(osc(o, OSC1_ON)).group) continue;
    const int mode = I(b + OSC1_MODE), src = I(b + OSC1_SRC);
    const bool sample = mode == OSC_SAMPLE, grain = sample && on(b + OSC1_GRAIN), track = on(b + OSC1_TRACK), phased = mode == OSC_DCO || mode == OSC_WAVE || mode == OSC_FM;
    if (r == OSC1_RATIO && sample && !track) return true;   // (a sample that does not follow the key is tuned by semi, fine and ratio)
    if (p.visParam >= 0) { const int c = (int)v[p.visParam]; if (!(c >= 0 && c < 32 && ((p.visMask >> c) & 1u))) return false; }
    switch (r) {
      case OSC1_ROUTE: return on(RES_ON) || on(FILTER_ON) || on(DRIVE_ON) || on(EQ_ON) || on(LOOP_ON);   // (else every way in is the same)
      case OSC1_PAN: return I(b + OSC1_ROUTE) != R_RES;   // (the resonator is mono)
      case OSC1_PITCH: case OSC1_HZ: return !(sample && !track);
      case OSC1_PHASE: case OSC1_DRIFT: return phased;
      case OSC1_SELFFM: return mode == OSC_DCO && (I(b + OSC1_WAVE) == W_SINE || (I(b + OSC1_WAVE) == W_MORPH && v[b + OSC1_SHAPE] < 0.3333f));   // (the sine's)
      case OSC1_SHAPE: return I(b + OSC1_WAVE) == W_MORPH || I(b + OSC1_WAVE) == W_PULSE;
      case OSC1_UNISON: return phased || (sample && !grain);
      case OSC1_DETUNE: case OSC1_SPREAD: return (phased || (sample && !grain)) && I(b + OSC1_UNISON) > 1;
      case OSC1_SHADOWHZ: return v[b + OSC1_SHADOW] > 0.001f;
      case OSC1_FOLDMIX: return v[b + OSC1_FOLD] > 0.002f;
      case OSC1_SWEEP: return std::fabs(v[PITCH_DEPTH]) > 0.01f || std::fabs(v[PITCH_DRIFT]) > 0.01f || v[PITCH_BOUNCE] > 0.001f;
      case OSC1_INDEX: return (src == S_COPY || src == S_DATA) && !on(b + OSC1_KEYPICK);
      case OSC1_KEYPICK: return src == S_COPY || src == S_DATA;
      case OSC1_ROOT: return track;
      case OSC1_LOOP: case OSC1_REVERSE: return !grain;
      case OSC1_LSTART: case OSC1_LEND: return !grain && on(b + OSC1_LOOP);
      case OSC1_GSIZE: case OSC1_GDENS: case OSC1_GBLUR: case OSC1_GSPREAD: return grain;
      case OSC1_GMORPH: return grain && (src == S_HAZE || src == S_METAL);
      case OSC1_ACURVE: return v[b + OSC1_ATTACK] > 0;
      case OSC1_HOLD: case OSC1_DCURVE: case OSC1_BREAK: return v[b + OSC1_SUSTAIN] < 0.999f;   // (at full sustain nothing decays: only the decay itself stays, as on any ADSR)
      case OSC1_BTIME: return v[b + OSC1_SUSTAIN] < 0.999f && v[b + OSC1_BREAK] < 0.999f;
      default: return true;
    }
  }
  for (int k = 0; k < 2; k++) {
    const int b = noise(k, NOISE1_ON) - NOISE1_ON, r = i - b;
    if (r < NOISE1_ON || param(i).group != param(noise(k, NOISE1_ON)).group) continue;
    switch (r) {
      case NOISE1_ROUTE: return on(RES_ON) || on(FILTER_ON) || on(DRIVE_ON) || on(EQ_ON) || on(LOOP_ON);
      case NOISE1_ACURVE: return v[b + NOISE1_ATTACK] > 0;
      case NOISE1_HOLD: case NOISE1_DCURVE: case NOISE1_BREAK: return v[b + NOISE1_SUSTAIN] < 0.999f;
      case NOISE1_BTIME: return v[b + NOISE1_SUSTAIN] < 0.999f && v[b + NOISE1_BREAK] < 0.999f;
      default: break;
    }
    break;
  }
  // the amp and the two MOD envelopes: a start level and a curve only with an attack; hold, the decay's curve and the
  // break only below full sustain
  for (int e = 0; e < 3; e++) {
    const int b = e == 0 ? AMP_DELAY : mod(e - 1, MOD1_DELAY), r = i - b;
    if (r < 0 || r > AMP_RELEASE - AMP_DELAY || param(i).group != param(b).group) continue;
    const float att = v[b + AMP_ATTACK - AMP_DELAY], sus = v[b + AMP_SUSTAIN - AMP_DELAY], brk = v[b + AMP_BREAK - AMP_DELAY];
    if (r == AMP_START - AMP_DELAY) return att > 0 || v[b] > 0;
    if (r == AMP_ACURVE - AMP_DELAY) return att > 0;
    if (r == AMP_HOLD - AMP_DELAY || r == AMP_DCURVE - AMP_DELAY || r == AMP_BREAK - AMP_DELAY) return sus < 0.999f;
    if (r == AMP_BTIME - AMP_DELAY) return sus < 0.999f && brk < 0.999f;
    break;
  }
  if (p.visParam >= 0) { const int c = (int)v[p.visParam]; if (!(c >= 0 && c < 32 && ((p.visMask >> c) & 1u))) return false; }
  const bool oscs = on(OSC1_ON) || on(OSC2_ON);
  // anything with a pitch: the oscillators, the resonator, a click tuned to the key, the loop at the key
  const bool pitched = oscs || on(RES_ON) || (on(CLICK_ON) && ((I(CLICK_MODE) == C_IMPULSE && v[CLICK_TONEKEY] > 0) || I(CLICK_MODE) == C_KNOCK)) || (on(LOOP_ON) && on(LOOP_KEY));
  switch (i) {
    case PLAY_TUNE: case PLAY_FINE: case PLAY_BEND: return pitched;
    case CLICK_ROUTE: return on(RES_ON) || on(FILTER_ON) || on(DRIVE_ON) || on(EQ_ON) || on(LOOP_ON);
    case RES_BENDT: return std::fabs(v[RES_BEND]) > 0.001f;
    case RES_R2: return I(RES_LINES) >= 2;
    case RES_R3: return I(RES_LINES) >= 3;
    case EQ_LOWF: return v[EQ_LOWG] != 0;   // (a band at 0 dB does nothing: its frequency appears with a gain)
    case EQ_P1F: case EQ_P1Q: return v[EQ_P1G] != 0;
    case EQ_P2F: case EQ_P2Q: return v[EQ_P2G] != 0;
    case EQ_HIGHF: return v[EQ_HIGHG] != 0;
    case NOISE1_PAN: return I(NOISE1_ROUTE) != R_RES;
    case NOISE2_PAN: return I(NOISE2_ROUTE) != R_RES;
    case CLICK_PAN: return I(CLICK_ROUTE) != R_RES;
    case CLICK_LEVEL: return I(CLICK_MODE) != C_KNOCK;   // (a knock strikes the oscillator's phase: its depth)
    case RES_F2: case RES_BLEND2: case RES_DROP2: return I(RES_WHICH) != 0;
    case RES_BLEND1: case RES_DROP1: return I(RES_WHICH) != 1;
    case FILTER_GAIN: return I(FILTER_TYPE) == F_LPG || (I(FILTER_TYPE) == F_CLEAN && I(FILTER_MODE) >= FM_PEAK);
    case DRIVE_POS: return on(FILTER_ON);
    case DRIVE_SHAPE: case DRIVE_AMT: case DRIVE_HARD: case DRIVE_BIAS: return v[DRIVE_MIX] > 0.001f;
    case PLAY_GLIDE: case PLAY_LEGATO: return I(PLAY_MODE) == PM_MONO || I(PLAY_MODE) == PM_DRONE;
    case PLAY_VOICES: return I(PLAY_MODE) == PM_POLY || I(PLAY_MODE) == PM_CHORD || I(PLAY_MODE) == PM_KIT;
    case OUT_BUS: return v[OUT_DRY] > 0.001f && v[OUT_CHAR] < 0.999f;
    case PAT_DUTY: return on(PAT_GATE);                       // (how long the gate lane holds each step open)
    case PAT_SMOOTH: return on(PAT_GATE) || on(PAT_PANON);   // (it smooths the gate and the pan; the pitch steps)
    // the pitch sweep moves the oscillators
    case PITCH_DEPTH: case PITCH_DRIFT: case PITCH_BOUNCE: return oscs;
    case PITCH_TIME: return oscs && (std::fabs(v[PITCH_DEPTH]) > 0.01f || v[PITCH_BOUNCE] > 0.001f);
    case PITCH_CURVE: case PITCH_SHAPE: case PITCH_KNEE: case PITCH_HOLD: case PITCH_DIR: case PITCH_VEL: return oscs && std::fabs(v[PITCH_DEPTH]) > 0.01f;
    case PITCH_DRIFTT: return oscs && std::fabs(v[PITCH_DRIFT]) > 0.01f;
    default: return true;
  }
}
// does moving parameter i from `before` to `after` change which other parameters matter (a knob that does)?
inline bool shownChanges(int i, float before, float after) {
  using namespace kp;
  auto flips = [&](float t) { return (before > t) != (after > t); };
  for (int o = 0; o < 2; o++) {
    if (i == osc(o, OSC1_UNISON)) return flips(1.5f);
    if (i == osc(o, OSC1_SHADOW)) return flips(0.001f);
    if (i == osc(o, OSC1_FOLD)) return flips(0.002f);
    if (i == osc(o, OSC1_ATTACK)) return flips(0.0f);
    if (i == osc(o, OSC1_SUSTAIN) || i == osc(o, OSC1_BREAK)) return flips(0.999f);
    if (i == osc(o, OSC1_GMORPH)) return flips(0.001f);   // (the other texture's print panel)
  }
  for (int k = 0; k < 2; k++) {
    if (i == noise(k, NOISE1_ATTACK)) return flips(0.0f);
    if (i == noise(k, NOISE1_SUSTAIN) || i == noise(k, NOISE1_BREAK)) return flips(0.999f);
  }
  for (int e = 0; e < 3; e++) {
    const int b = e == 0 ? AMP_DELAY : mod(e - 1, MOD1_DELAY);
    if (i == b || i == b + AMP_ATTACK - AMP_DELAY) return flips(0.0f);
    if (i == b + AMP_SUSTAIN - AMP_DELAY || i == b + AMP_BREAK - AMP_DELAY) return flips(0.999f);
  }
  if (i == PITCH_DEPTH || i == PITCH_DRIFT) return (std::fabs(before) > 0.01f) != (std::fabs(after) > 0.01f);
  if (i == PITCH_BOUNCE) return flips(0.001f);
  if (i == EQ_LOWG || i == EQ_P1G || i == EQ_P2G || i == EQ_HIGHG) return (before != 0) != (after != 0);
  if (i == RES_BEND) return (std::fabs(before) > 0.001f) != (std::fabs(after) > 0.001f);
  if (i == CLICK_TONEKEY) return flips(0.0f);
  if (i == RES_LINES) return (before >= 1.5f) != (after >= 1.5f) || (before >= 2.5f) != (after >= 2.5f);
  for (int o = 0; o < 2; o++) if (i == osc(o, OSC1_SHAPE)) return (before < 0.3333f) != (after < 0.3333f);
  if (i == DRIVE_MIX || i == OUT_DRY) return flips(0.001f);
  if (i == OUT_CHAR) return flips(0.999f);
  return false;
}

}  // namespace kr
