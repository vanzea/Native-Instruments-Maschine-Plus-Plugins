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
//   - 1.2: WaivOps drum loops by Patchbanks (CC BY 4.0), as measured by Jeroen for his Endless Set: which
//     steps the kick, the hats and the clap really use, and where a phrase changes (see kPatterns and turnWeight).
//   - K.J. Werner, J.S. Abel, J.O. Smith, "The TR-808 Cymbal" (2014): six square waves at 205, 304, 370,
//     523, 540 and 800 Hz, band-passes at 3440 and 7100 Hz, a high-pass that resonates near 10.5 kHz.
// The kick is the 808 model of Diep (diep_engine.h). The other voices follow the way the 808 makes them, not
// its circuits part by part.
//
// HOW IT IS BUILT
//   Seq      which voice plays when, and how loud
//   Voices   the sounds but the kick; KickExtra adds to the kick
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
// The ids 0-87 are those of version 1.0; later ones were added behind them, so that saved projects keep their
// meaning. kOrder, below, decides the order in which the host shows them.
enum Id {
    pGroove, pKick, pDensity, pVary, pFill, pSwing, pAccent, pVolume,                    // 1: groove
    pLevel, pHits = pLevel + NV, pSteps = pHits + NV, pRotate = pSteps + NV,             // 2-5
    pTune = pRotate + NV, pDecay = pTune + NV, pSend = pDecay + NV,                      // 6-8
    pPunch = pSend + NV, pDive, pClick, pKickDrive, pDuck, pDuckTime, pDrift, pDust,     // 9: kick and feel
    pEchoTime, pFeedback, pEchoTone, pEchoLevel, pWobble, pChamber, pSize, pWidth,       // 10: dub
    pFilter, pReso, pCrunch, pGlue, pChoke, pReset, pSeed, pClock,                       // 11: bus and clock
    // ---- added in 1.1
    pSigh, pAttack, pClickTone, pKnock, pKickVel, pKickType, pKickEdge, pSquash, pBias, pRumble, pRumbTime, pRumbTone,
    pTone, pShape = pTone + NV, pPan = pShape + NV,
    pToneDrift = pPan + NV, pVelDecay, pClapLate, pTops,
    // ---- added in 1.2
    pPattern, pExtra = pPattern + NV, pExtraVel, pExtraStep, pPhrase, pTurn,
    kNumParams };
static const int kNumParams11 = pPattern;   // how many there were in 1.1
static const int kNumParams10 = pSigh;      // how many there were in 1.0
enum Curve { LIN, LOG, INT, LIST };
struct Def { const char* name; double lo, hi, def; const char* unit; Curve curve; };
static const Def kDefs[kNumParams] = {
    {"Groove", 0, 21, 0, "", LIST}, {"KickMode", 0, 2, 0, "On|Mute|Ghost", LIST}, {"Density", 0, 100, 50, "%", LIN}, {"Vary", 0, 100, 25, "%", LIN},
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
    // ---- 1.1: more about the kick
    {"Sigh", 0, 7, .4, "st", LIN}, {"Attack", 0, 40, 0, "ms", LIN}, {"ClickTone", 200, 8000, 1800, "Hz", LOG}, {"Knock", 0, 100, 0, "%", LIN}, {"KickVel", 0, 100, 70, "%", LIN},
    {"DriveType", 0, 4, 0, "Warm|Hard|Fold|Octave|Crush", LIST}, {"DriveTone", 150, 9000, 1800, "Hz", LOG}, {"Squash", 0, 100, 70, "%", LIN}, {"Bias", -100, 100, 25, "%", LIN},
    {"Rumble", 0, 100, 0, "%", LIN}, {"RumbTime", .1, 3, .7, "s", LOG}, {"RumbTone", 50, 400, 110, "Hz", LOG},
    // tone: dark to bright. 0 = as in 1.0
    {"Kick Tone", -100, 100, 0, "", LIN}, {"CH Tone", -100, 100, 0, "", LIN}, {"OH Tone", -100, 100, 0, "", LIN}, {"Shk Tone", -100, 100, 0, "", LIN},
    {"Rim Tone", -100, 100, 0, "", LIN}, {"Clap Tone", -100, 100, 0, "", LIN}, {"Cga Tone", -100, 100, 0, "", LIN}, {"Tik Tone", -100, 100, 0, "", LIN},
    // shape: a different thing for each voice
    {"KickShape", -100, 100, 0, "", LIN}, {"CH Metal", -100, 100, 0, "", LIN}, {"OH Metal", -100, 100, 0, "", LIN}, {"Shk Swell", -100, 100, 0, "", LIN},
    {"Rim Bite", -100, 100, 0, "", LIN}, {"ClapSpread", -100, 100, 0, "", LIN}, {"Cga Bend", -100, 100, 0, "", LIN}, {"Tik Grain", -100, 100, 0, "", LIN},
    // pan, before Width
    {"Kick Pan", -100, 100, 0, "", LIN}, {"CH Pan", -100, 100, 35, "", LIN}, {"OH Pan", -100, 100, -30, "", LIN}, {"Shk Pan", -100, 100, 55, "", LIN},
    {"Rim Pan", -100, 100, -25, "", LIN}, {"Clap Pan", -100, 100, 0, "", LIN}, {"Cga Pan", -100, 100, 40, "", LIN}, {"Tik Pan", -100, 100, -60, "", LIN},
    {"ToneDrift", 0, 100, 0, "%", LIN}, {"VelDecay", 0, 100, 0, "%", LIN}, {"ClapLate", 0, 40, 4, "ms", LIN}, {"Tops", -24, 6, 0, "dB", LIN},
    // ---- 1.2: patterns (0 = Even: Hits, Steps and Rotate, as before), extra kicks, and phrases
    {"Kick Pat", 0, 12, 0, "", LIST}, {"CH Pat", 0, 12, 0, "", LIST}, {"OH Pat", 0, 12, 0, "", LIST}, {"Shk Pat", 0, 12, 0, "", LIST},
    {"Rim Pat", 0, 12, 0, "", LIST}, {"Clap Pat", 0, 12, 0, "", LIST}, {"Cga Pat", 0, 12, 0, "", LIST}, {"Tik Pat", 0, 12, 0, "", LIST},
    {"KickExtra", 0, 100, 0, "%", LIN}, {"ExtraVel", 0, 100, 60, "%", LIN}, {"ExtraStep", 0, 7, 0, "Auto|15|16|12|3|7|10|4", LIST},
    {"Phrase", 0, 2, 0, "Off|2 bars|4 bars", LIST}, {"Turn", 0, 100, 50, "%", LIN},
};
// The order in the host, eight per page.
static const int kOrder[kNumParams] = {
    pGroove, pKick, pDensity, pVary, pFill, pSwing, pAccent, pVolume,                          // 1 groove
    pPunch, pDive, pSigh, pAttack, pClick, pClickTone, pKnock, pKickVel,                       // 2 kick: body
    pKickDrive, pKickType, pKickEdge, pSquash, pBias, pRumble, pRumbTime, pRumbTone,           // 3 kick: dirt and rumble
#define ROW(p) p, p + 1, p + 2, p + 3, p + 4, p + 5, p + 6, p + 7
    ROW (pLevel), ROW (pHits), ROW (pSteps), ROW (pRotate), ROW (pPattern),                    // 4-8
    ROW (pTune), ROW (pDecay), ROW (pTone), ROW (pShape), ROW (pPan), ROW (pSend),             // 9-14
#undef ROW
    pDuck, pDuckTime, pDrift, pToneDrift, pVelDecay, pClapLate, pTops, pDust,                  // 15 feel
    pEchoTime, pFeedback, pEchoTone, pEchoLevel, pWobble, pChamber, pSize, pWidth,             // 16 dub
    pFilter, pReso, pCrunch, pGlue, pChoke, pReset, pSeed, pClock,                             // 17 bus and clock
    pExtra, pExtraVel, pExtraStep, pPhrase, pTurn };                                           // 18 variation
inline double toPlain (int id, double n) {
    const Def& d = kDefs[id]; n = std::min (1.0, std::max (0.0, n));
    if (d.curve == LIST || d.curve == INT) return d.lo + std::floor (n * (d.hi - d.lo) + .5);
    return d.curve == LOG ? d.lo * std::pow (d.hi / d.lo, n) : d.lo + (d.hi - d.lo) * n;
}
inline double toNorm (int id, double v) { const Def& d = kDefs[id]; return d.curve == LOG ? std::log (v / d.lo) / std::log (d.hi / d.lo) : (v - d.lo) / (d.hi - d.lo); }

// ================================================================== patterns
// A Euclidean rhythm is always even; many real ones are not. Twelve fixed patterns per voice fill that gap.
// Kick, closed hat and open hat: common bars from the WaivOps tables that Hits, Steps and Rotate can't make,
// the most used first. The clap's first four too; the tables' other claps, and all percussion, are mostly the
// kick leaking in, so those patterns and the ones of shaker, rim, conga and tik were written for Kelder.
struct Pattern { const char* name; const char* steps; };
static const int kNumPatterns = 12;
static const Pattern kPatterns[NV][kNumPatterns] = {
    // kick: four on the floor and the extra steps in the name; the last one is broken
    {{"+15", "x...x...x...x.x."}, {"+16", "x...x...x...x..x"}, {"+12 15", "x...x...x..xx.x."}, {"+3", "x.x.x...x...x..."}, {"+12", "x...x...x..xx..."}, {"+7", "x...x.x.x...x..."},
     {"+10", "x...x...xx..x..."}, {"+4", "x..xx...x...x..."}, {"+11", "x...x...x.x.x..."}, {"+8", "x...x..xx...x..."}, {"+7 15", "x...x.x.x...x.x."}, {"Broken", "x.....x.x...x..."}},
    {{"Pickup", "..x...x...x..xx."}, {"Lift", "..x.x.x...x.x.x."}, {"Pairs", "..xx..xx..xx..xx"}, {"Hop", "x.x...x.x.x...x."}, {"Push", "xx..xx..xx..xx.."}, {"Off run", "..x.x.x.x.x.x.x."},
     {"Beats 15", "x...x...x...x.x."}, {"Step", "x...x.x.x...x.x."}, {"Back", "....x.x.....x.x."}, {"Tail", "x.x.x.x.x.x.xxx."}, {"Gallop", "x.xxx.x.x.xxx.x."}, {"Nine", "xxx.xxx.xxx..xx."}},
    {{"3 15", "..x...........x."}, {"3 7", "..x...x........."}, {"11 15", "..........x...x."}, {"7 11", "......x...x....."}, {"3 7 15", "..x...x.......x."}, {"3 7 11", "..x...x...x....."},
     {"3 11 15", "..x.......x...x."}, {"7 11 15", "......x...x...x."}, {"All +14", "..x...x...x..xx."}, {"Lift", "..x.x.x...x.x.x."}, {"All +5", "..x.x.x...x...x."}, {"All +1", "x.x...x...x...x."}},
    {{"Gaps", "xxx.xx.xxxx.xx.x"}, {"Waves", "x.xxx.xxxxx.xxx."}, {"Half", "........x.xxx.xx"}, {"Breath", "xxxxxx..xxxxxx.."}, {"Late", "...x...x...x..xx"}, {"Skip", "x.xx.x..x.xx.xxx"},
     {"Ends", "......xx......xx"}, {"Fours", "xxxx....xxxx...."}, {"Answer", "....xxxx....xxxx"}, {"Lean", ".xxx..xx.xxx..xx"}, {"Few", "..x..x....x..x.."}, {"Roll", "x.x.x.xxx.x.xxxx"}},
    {{"5 13 16", "....x.......x..x"}, {"4 11", "...x......x....."}, {"4 7 11", "...x..x...x....."}, {"12 15", "...........x..x."}, {"8 15", ".......x......x."}, {"7 10", "......x..x......"},
     {"4 12 15", "...x.......x..x."}, {"5 12", "....x......x...."}, {"4 6 15", "...x.x........x."}, {"8 11", ".......x..x....."}, {"5 8 13", "....x..x....x..."}, {"3 6 11 14", "..x..x....x..x.."}},
    {{"5 13 15", "....x.......x.x."}, {"5 11 13", "....x.....x.x..."}, {"5 12 13", "....x......xx..."}, {"5 8 13", "....x..x....x..."}, {"5 8 10 13", "....x..x.x..x..."}, {"5 13 16", "....x.......x..x"},
     {"5 16", "....x..........x"}, {"5 13 14", "....x.......xx.."}, {"4 5 13", "...xx.......x..."}, {"5 10", "....x....x......"}, {"13 16", "............x..x"}, {"8 13", ".......x....x..."}},
    {{"Talk", "..x..xx....x..x."}, {"Turn", "...x......x..x.."}, {"Low", "......xx......x."}, {"Son", "x..x..x...x.x..."}, {"Rumba", "x..x...x..x.x..."}, {"Pairs", "...x..xx...x..xx"},
     {"Late", "..........x..xx."}, {"Push", "...x...x...x..x."}, {"Call", "..xx......x....."}, {"Reply", ".......x..xx...."}, {"Walk", "..x...xx..x...x."}, {"One", "..............xx"}},
    {{"Dots", ".x....x......x.."}, {"Morse", ".x.x......x..x.."}, {"Ends", ".............x.x"}, {"Limp", "...x.x.....x.x.."}, {"Web", ".x..x..x...x.x.x"}, {"Sparse", ".......x.....x.."},
     {"Chain", ".xx..xx..xx..xx."}, {"Late", "...x...x.......x"}, {"Tumble", ".....x.x.x......"}, {"Clock", ".x...x...x...x.x"}, {"Two", "...........x.x.."}, {"Rain", ".x.xx.x..x.xx..x"}},
};
// Where a phrase changes, per step: how often bars 2 to 4 of a loop differ from its first bar there. Rounded
// from the 2- and 4-bar phrases of the same tables; nearly everything happens around the bar line.
static const double turnWeight[16] = {10, 4, 15, 1, 1, 1, 4, 1, 3, 4, 2, 7, 2, 4, 34, 12};
static const double extraWeight[7] = {34, 30, 12, 8, 7, 5, 4};      // the steps of ExtraStep, in its order
static const int extraStep[7] = {14, 15, 11, 2, 6, 9, 3};

// ================================================================== grooves
// A groove is the defaults above plus these changes. It leaves the Kick switch, Volume and Clock alone.
struct Change { int id; double v; };
struct Groove { const char* name; Change c[48]; };      // a list ends at {-1, 0}
#define LANE(v, level, hits, steps, rot) {pLevel + v, level}, {pHits + v, hits}, {pSteps + v, steps}, {pRotate + v, rot}
#define OFF(v) {pLevel + v, 0}
static const int kNumGrooves = 22;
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
    // ---- 1.1: two grooves around the kick
    // the kick's own echo of low rumble fills the space between the beats
    {"Rumble", {OFF (SHAKER), LANE (CHAT, 60, 4, 16, 2), OFF (OHAT), LANE (RIM, 45, 3, 16, 3), LANE (TIK, 45, 5, 16, 1), {pRumble, 65}, {pRumbTime, .8}, {pRumbTone, 95}, {pDecay + KICK, .45}, {pClick, 28}, {pClickTone, 2600}, {pKnock, 25}, {pSwing, 52}, {pDuck, 50}, {pChamber, 40}, {pSize, 70}, {-1, 0}}},
    // a dirty, short kick and dry, noisy tops
    {"Raw cellar", {{pLevel + KICK, 50}, LANE (CLAP, 55, 2, 16, 4), OFF (RIM), LANE (CHAT, 55, 8, 16, 1), LANE (OHAT, 55, 4, 16, 2), OFF (SHAKER), LANE (TIK, 50, 3, 8, 1), {pChoke, 0}, {pKickDrive, 55}, {pKickType, 1}, {pKickEdge, 2600}, {pShape + KICK, 15}, {pDecay + KICK, .42}, {pKnock, 40}, {pClick, 35}, {pShape + CHAT, -45}, {pShape + OHAT, -30}, {pShape + CLAP, -35}, {pTone + CLAP, 25}, {pSwing, 54}, {pCrunch, 25}, {pGlue, 40}, {pChamber, 15}, {pEchoLevel, 30}, {pDust, 25}, {-1, 0}}},
    // ---- 1.2: grooves on the real patterns. The first three are for dub: few hits, long spaces.
    // hats between the beats that only pick up before the bar line; the rim answers once
    {"Deep pulse", {LANE (CHAT, 48, 4, 16, 2), {pPattern + CHAT, 1}, LANE (RIM, 55, 2, 16, 4), {pPattern + RIM, 4}, LANE (OHAT, 0, 1, 16, 14), LANE (SHAKER, 28, 12, 16, 1), {pPattern + SHAKER, 7}, {pSend + RIM, 80}, {pFeedback, 66}, {pEchoTone, 1500}, {pChamber, 40}, {pSwing, 54}, {pExtra, 25}, {pPhrase, 2}, {pTurn, 35}, {pFill, 0}, {pVary, 10}, {-1, 0}}},
    // almost nothing but kick, one hat and its echo
    {"Slow burn", {OFF (SHAKER), LANE (CHAT, 40, 4, 16, 2), LANE (OHAT, 42, 1, 16, 14), {pPattern + OHAT, 1}, LANE (RIM, 50, 2, 16, 4), {pPattern + RIM, 2}, {pSend + RIM, 90}, {pSend + OHAT, 45}, {pFeedback, 74}, {pEchoTone, 1200}, {pEchoTime, 2}, {pChamber, 50}, {pSize, 75}, {pSwing, 53}, {pExtra, 15}, {pExtraStep, 2}, {pPhrase, 2}, {pTurn, 25}, {pFill, 0}, {pVary, 0}, {pDust, 30}, {-1, 0}}},
    // no backbeat: soft double hats and wooden taps
    {"Undergrowth", {OFF (RIM), OFF (OHAT), LANE (CHAT, 38, 8, 16, 2), {pPattern + CHAT, 3}, LANE (TIK, 50, 3, 16, 1), {pPattern + TIK, 1}, LANE (CONGA, 45, 3, 16, 3), {pPattern + CONGA, 2}, OFF (SHAKER), {pTone + CHAT, -25}, {pSend + CONGA, 55}, {pFeedback, 60}, {pChamber, 42}, {pSwing, 55}, {pExtra, 20}, {pPhrase, 2}, {pTurn, 45}, {pFill, 0}, {pVary, 15}, {-1, 0}}},
    // house: hats lift over the backbeat, clap with a pickup, the kick stumbles into the next bar
    {"Warehouse", {OFF (RIM), LANE (CLAP, 62, 2, 16, 4), {pPattern + CLAP, 1}, LANE (CHAT, 52, 6, 16, 2), {pPattern + CHAT, 2}, LANE (OHAT, 52, 4, 16, 2), LANE (SHAKER, 30, 12, 16, 1), {pChoke, 0}, {pSwing, 57}, {pExtra, 45}, {pPhrase, 1}, {pTurn, 50}, {pChamber, 18}, {pEchoLevel, 22}, {-1, 0}}},
    {"Back room", {LANE (CLAP, 55, 2, 16, 4), LANE (RIM, 42, 2, 16, 7), {pPattern + RIM, 6}, LANE (CHAT, 50, 7, 16, 2), {pPattern + CHAT, 4}, LANE (OHAT, 50, 2, 16, 2), {pPattern + OHAT, 3}, LANE (CONGA, 50, 5, 16, 3), {pPattern + CONGA, 1}, {pSwing, 58}, {pExtra, 30}, {pPhrase, 2}, {pTurn, 60}, {pChamber, 22}, {-1, 0}}},
    // straight and busy, after the 909 loops
    {"Nine", {OFF (RIM), OFF (SHAKER), LANE (CLAP, 60, 2, 16, 4), LANE (CHAT, 50, 11, 16, 0), {pPattern + CHAT, 12}, LANE (OHAT, 55, 4, 16, 2), LANE (TIK, 40, 2, 16, 11), {pPattern + TIK, 11}, {pSwing, 51}, {pExtra, 40}, {pExtraStep, 2}, {pPhrase, 2}, {pTurn, 50}, {pKickDrive, 30}, {pClick, 30}, {pEchoLevel, 20}, {pChamber, 15}, {-1, 0}}},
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
        // ---- the phrase: which bar of it is this, and how much may change here (bars 2, 3 and 4: see turnWeight)
        const int plen = p[pPhrase] < .5 ? 1 : p[pPhrase] < 1.5 ? 2 : 4, pbar = bar % plen; static const double share[4] = {0, .7, .15, 1};
        const double turn = p[pTurn] / 100 * (plen == 2 ? pbar : plen == 4 ? share[pbar] : 0);
        int n = 0;
        for (int v = 0; v < NV; v++) {
            const Mut& m = mut[v];
            int len = (int)p[pSteps + v], hits = std::min (len, std::max (0, (int)p[pHits + v] + (p[pHits + v] > 0 ? m.hits : 0))), rot = (int)p[pRotate + v] + m.rot;
            bool pat[16]; const int fixed = (int)p[pPattern + v];
            // a fixed pattern has its own hits and is a bar long; Hits, Steps and Rotate don't count then
            if (fixed > 0) { len = 16; rot = 0; hits = 0; const char* x = kPatterns[v][fixed - 1].steps; for (int k = 0; k < 16; k++) hits += pat[k] = x[k] == 'x'; }
            else euclid (hits, len, pat);
            // lengths that fit in a bar follow the bar; the others run on through it
            const long long at = 16 % len == 0 ? inBar : count; const int i = (int)(((at - rot) % len + len) % len);
            bool hit = pat[i];
            // ---- the turn: one or two steps of this bar are switched over. The same ones every time the phrase
            // comes round, so that it is heard as a phrase. The kick is left to KickExtra.
            if (turn > 0 && v != KICK && hits > 0) for (int k = 0; k < 2; k++) {
                if (hash (v + 300 + 20 * k, (uint32_t)pbar, seed) >= turn * (k ? .45 : 1)) continue;
                if (pick (turnWeight, 16, hash (v + 350 + 20 * k, (uint32_t)pbar, seed)) != inBar) continue;
                if (v == CLAP && (inBar == 4 || inBar == 12)) continue;      // the backbeat stays
                if (!hit || hits > 1) hit = !hit;
            }
            bool extra = false; double vel = 1 - acc * (1 - weight (v, inBar)); bool ghost = false;
            // Density under 50 % takes the least important hits away first, over 50 % it adds ghost notes.
            if (hit && v != KICK && dens < .5) { const double rank = .65 * weight (v, inBar) + .35 * hash (v, i, seed); if (rank < (.5 - dens) * 2.04 && !(v == CLAP && dens > .1)) hit = false; }
            const bool soft = v == CHAT || v == SHAKER || v == RIM || v == CONGA || v == TIK;
            if (!hit && soft && hits > 0) {
                const double more = std::max (0.0, dens - .5) * .9 + (m.ghosts ? .12 : 0);
                if (hash (v + 40 * m.ghosts, inBar, seed + 7) < more) { hit = ghost = true; }
            }
            if (m.rest && v != KICK) hit = false;
            // ---- an extra kick, mostly just before the next bar and mostly in the last of four bars
            if (v == KICK && !hit && hits > 0 && p[pExtra] > 0) {
                static const double often[4] = {.45, .7, .4, 1}; const uint32_t b4 = (uint32_t)(bar & 3);
                const int want = p[pExtraStep] < .5 ? extraStep[pick (extraWeight, 7, hash (401, b4, seed))] : extraStep[(int)p[pExtraStep] - 1];
                if (inBar == want && hash (400, b4, seed) < p[pExtra] / 100 * often[b4] + (b4 == 3 && p[pExtra] > 99 ? 1 : 0)) hit = extra = true;
            }
            double send = -1;
            // the source pattern's soft rim just before the bar line, every other bar
            if (v == RIM && !fixed && !hit && hits == 2 && len == 16 && inBar == 15 && (bar & 1)) { hit = ghost = true; }
            // ---- fills: the end of every 4 bars, more at the end of every 8
            if (fill > 0 && end4 && inBar >= (end8 ? 10 : 13)) {
                const double h = hash (v + 100, inBar + 16 * (bar & 63), seed);
                if (v == KICK && end8 && inBar >= 12 && fill > .5) hit = false;                       // room before the one
                if (soft && !hit && hits > 0 && h < fill * (v == SHAKER ? .5 : .32)) { hit = true; ghost = true; vel = .5 + .5 * (inBar - 10) / 6.0; }
                if ((v == RIM || v == CLAP || v == TIK) && hit && h < fill * 1.2) send = 1;          // the dub throw: this one goes all the way into the echo
                if (v == OHAT && end8 && inBar == 14 && hits > 0) hit = true;
            }
            if (!hit) continue;
            if (extra) vel = p[pExtraVel] / 100;
            if (ghost && vel == 1 - acc * (1 - weight (v, inBar))) vel *= .45;
            // ---- timing: swing on every second 16th, the clap a little late, and drift
            double delay = 0; if (inBar & 1) delay = (p[pSwing] / 50 - 1) * stepLen;
            const double drift = p[pDrift] / 100;
            if (v == CLAP) delay += p[pClapLate] / 1000 * sr;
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
    // picks a place from a list of weights; x from 0 to 1
    static int pick (const double* w, int n, double x) { double t = 0; for (int i = 0; i < n; i++) t += w[i]; x *= t; for (int i = 0; i < n; i++) { x -= w[i]; if (x < 0) return i; } return n - 1; }
    struct Mut { int hits = 0, rot = 0; int ghosts = 0; bool rest = false; };
    // One small change to a voice for the next four bars. Voices that carry the pulse (hits evenly on the
    // beat grid, such as off-beat hats) are never moved; they only get ghost notes. After four bars the
    // change is gone or replaced, so the groove keeps coming back to what the knobs say.
    void mutate (int v, const double* p, double vary) {
        mut[v] = Mut (); const double a = rng.uni (), b = rng.uni ();
        if (bar == 0 || a >= vary * .7) return;
        const int len = (int)p[pSteps + v], hits = (int)p[pHits + v]; if (hits <= 0) return;
        const bool pulse = v == CLAP || v == OHAT || p[pPattern + v] > .5 || (len % 4 == 0 && hits % (len / 4) == 0 && (int)p[pRotate + v] % 2 == 0);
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
    void setSampleRate (double s) { sr = s; clear (); for (double& x : seen) x = 1e9; }
    void clear () {
        for (V& v : vs) v = V (); for (Hat& h : hat) h.clear (); for (Svf* f : {&shHp, &shLp, &clBp, &clHp, &tkBp, &rimHp}) f->clear ();
    }
    // Tune in semitones, decay in seconds, Tone and Shape from -1 to 1, per voice. Filters are only worked
    // out again when one of their knobs moved.
    void setup (const double* p) {
        for (int v = 1; v < NV; v++) {
            const double key = p[pTune + v] + 1000 * p[pTone + v]; tone[v] = p[pTone + v] / 100; shape[v] = p[pShape + v] / 100;
            if (key != seen[v]) { seen[v] = key; ratio[v] = std::exp2 (p[pTune + v] / 12); retune (v); }
            decay[v] = p[pDecay + v]; if (!vs[v].on) fall[v] = std::exp (-6.908 / (decay[v] * sr)); else fall[v] = std::exp (-6.908 / (decay[v] * vs[v].longer * sr));
        }
        cutFall = std::exp (-6.908 / (.02 * sr)); choke = p[pChoke] > .5; toneDrift = p[pToneDrift] / 100; velDecay = p[pVelDecay] / 100;
    }
    void trigger (int v, double vel, int variant) {
        V& x = vs[v]; x.vel = vel; x.t = 0; x.on = true; x.variant = variant; x.env = 1;
        x.off = toneDrift > 0 ? std::exp2 (toneDrift * .17 * drift.bi ()) : 1;                       // up to two semitones either way
        x.longer = velDecay > 0 ? std::exp2 (velDecay * 2.4 * (vel - .75)) : 1; fall[v] = std::exp (-6.908 / (decay[v] * x.longer * sr));      // loud notes ring longer
        if (v == CHAT && choke && vs[OHAT].on) vs[OHAT].cut = true;
        if (v == OHAT) x.cut = false;
        if (v == CONGA) { static const double hz[3] = {190, 280, 410}; x.w = 2 * kPi * hz[variant] * ratio[v] * x.off / sr; x.p1 = 0; }      // low, mid and high conga
        if (v == RIM) { x.p1 = x.p2 = 0; }
        if (v == TIK) { static const double hz[3] = {1500, 2700, 4300}; tkBp.set (hz[variant] * ratio[v] * x.off * std::exp2 (tone[v] * 1.6), 6, sr); x.p1 = 0; x.w = 2 * kPi * hz[variant] * .5 * ratio[v] * x.off / sr; }
    }
    // One sample of every voice, into out[1..7].
    void tick (double* out) {
        for (int v = 1; v < NV; v++) out[v] = 0;
        const double noise = rng.bi ();
        // ---- hats: six square waves, band-pass, high-pass. Metal: left more hiss, right more of the ringing
        for (int k = 0; k < 2; k++) {
            const int v = k ? OHAT : CHAT; V& h = vs[v]; if (!h.on) continue;
            const double metal = hat[k].tick (noise, ratio[v] * h.off, shape[v], sr);
            h.env *= h.cut ? cutFall : fall[v]; out[v] = metal * attack (h, k ? .0006 : .0004) * h.env * h.vel; end (h);
        }
        // ---- shaker: high noise that swells and falls; every third stroke is rounder. Swell: how slowly it rises
        V& s = vs[SHAKER];
        if (s.on) { shHp.run (noise); shLp.run (shHp.hp); const double rise = (s.variant == 1 ? .014 : .006) * std::exp2 (shape[SHAKER] * 2.3) * s.off; s.t += 1 / sr; const double a = s.t < rise ? s.t / rise : 1; if (s.t >= rise) s.env *= fall[SHAKER]; out[SHAKER] = shLp.lp * a * a * s.env * s.vel * 1.3; end (s); }
        // ---- rim: two short resonances (about 1670 and 455 Hz) pushed into clipping, then a high-pass.
        //      Tone: more of the low or of the high one. Bite: how hard it is pushed
        V& r = vs[RIM];
        if (r.on) { const double q = ratio[RIM] * r.off, hi = std::min (1.6, 1 + tone[RIM]), lo = std::min (1.6, 1 - tone[RIM]), push = 2.6 * std::exp2 (shape[RIM] * 2);
            r.env *= fall[RIM]; r.p1 += 2 * kPi * 1667 * q / sr; r.p2 += 2 * kPi * 455 * q / sr; r.t += 1 / sr; const double y = (std::sin (r.p1) * .8 * hi + std::sin (r.p2) * .9 * lo) * r.env + noise * .25 * std::exp (-r.t * 2500); rimHp.run (std::tanh (y * push) * r.vel * biteFix); out[RIM] = rimHp.hp * .9 * std::min (1.0, r.env * 40); end (r); }
        // ---- clap: noise around 1 kHz, three quick bursts and a tail. Spread: the time between the bursts
        V& k = vs[CLAP];
        if (k.on) {
            const double gap = .0105 * std::exp2 (shape[CLAP] * 1.4), sharp = 260 * .0105 / gap;
            k.t += 1 / sr; const double t = k.t; double e; if (t < gap) e = std::exp (-t * sharp); else if (t < 2 * gap) e = std::exp (-(t - gap) * sharp); else if (t < 3 * gap) e = std::exp (-(t - 2 * gap) * sharp); else { k.env *= fall[CLAP]; e = k.env * .75; }
            if (t < 3 * gap) k.env = 1;
            clBp.run (noise); clHp.run (clBp.bp * 1.5 + noise * (.1 + .12 * std::max (0.0, tone[CLAP]))); out[CLAP] = clHp.hp * e * k.vel * 1.5; end (k); }
        // ---- conga: a sine that starts sharp, a touch of skin noise. Tone: rounder or harder. Bend: how sharp
        V& g = vs[CONGA];
        if (g.on) { const double b = shape[CONGA], up = b < 0 ? .16 * (1 + b) : .16 + 1.1 * b * b, slow = 90 / (1 + 3 * std::max (0.0, b)), hard = 1.35 * std::exp2 (tone[CONGA] * 1.8);
            g.env *= fall[CONGA]; g.t += 1 / sr; g.p1 += g.w * (1 + up * std::exp (-g.t * slow) * (.5 + .5 * g.vel)); out[CONGA] = (std::tanh (std::sin (g.p1) * hard) * congaFix * .85 + noise * .12 * std::exp2 (tone[CONGA] * 1.5) * std::exp (-g.t * 700)) * g.env * g.vel; end (g); }
        // ---- tik: a grain of filtered noise with a tiny tone in it; three colours, spread over the steps.
        //      Grain: left a clean blip, right only noise
        V& i = vs[TIK];
        if (i.on) { const double n = shape[TIK], hiss = n < 0 ? .8 * (1 + n) : .8 + .8 * n, blip = n < 0 ? .35 * (1 - 2.2 * n) : .35 * (1 - n);
            i.env *= fall[TIK]; i.p1 += i.w; tkBp.run (noise * hiss + (i.t == 0 ? 4 : 0) + std::sin (i.p1 + 2 * std::sin (i.p1 * 1.41) * i.env) * blip); i.t += 1 / sr; out[TIK] = std::tanh (tkBp.bp * 1.4) * i.env * i.vel; end (i); }
    }
private:
    struct V { bool on = false, cut = false; double vel = 0, env = 0, t = 0, p1 = 0, p2 = 0, w = 0, off = 1, longer = 1; int variant = 0; };
    // The metal of a hat. Both hats have their own, so that each can have its own tune and tone.
    struct Hat {
        double ph[6], gain = 1; Svf bp, low, hp, hp2;      // gain keeps the loudness about equal when Tone moves
        Hat () { clear (); }
        void clear () { for (int i = 0; i < 6; i++) ph[i] = .13 * i; for (Svf* f : {&bp, &low, &hp, &hp2}) f->clear (); }
        void set (double q, double bright, double sr) { bp.set (7100 * q * bright, 1.1, sr); low.set (3440 * q, 2, sr); hp.set (6800 * q * bright, .8, sr); hp2.set (9000 * q * bright, 1.5, sr); gain = bright < 1 ? std::pow (bright, .65) : std::pow (bright, 1.0); }
        double tick (double noise, double r, double metal, double sr) {
            static const double f[6] = {205.3, 304.4, 369.6, 522.7, 540, 800}; double m = 0;
            for (int i = 0; i < 6; i++) { const double d = f[i] * r / sr; ph[i] += d; if (ph[i] >= 1) { ph[i] -= 1; } m += square (ph[i], d); }
            const double hiss = metal < 0 ? .06 - .1 * metal : .06 * (1 - metal), ring = metal < 0 ? 1 + metal : 1; m = m / 6 * ring;
            bp.run (m + noise * hiss); hp.run (bp.bp * 1.6 + bp.hp * .35); hp2.run (hp.hp); double y = hp2.hp * 3.2 * gain;
            if (metal > 0) { low.run (m); y += low.bp * metal * .9; }      // the 808 cymbal's lower band
            return y;
        }
    };
    static void end (V& v) { if (v.env < 1e-4) v.on = false; }
    double attack (V& v, double len) { v.t += 1 / sr; return v.t < len ? v.t / len : 1; }
    // square wave (48 % duty) with its corners rounded, so that it doesn't alias
    static double blep (double t, double d) { if (t < d) { t /= d; return t + t - t * t - 1; } if (t > 1 - d) { t = (t - 1) / d; return t * t + t + t + 1; } return 0; }
    static double square (double p, double d) { const double q = p + .52 >= 1 ? p + .52 - 1 : p + .52; return (p < .48 ? 1 : -1) + blep (p, d) - blep (q, d); }
    void retune (int v) {
        const double r = ratio[v], t = tone[v];
        if (v == CHAT || v == OHAT) hat[v == OHAT].set (std::sqrt (r), std::exp2 (t * (t < 0 ? 1.3 : .55)), sr);
        if (v == SHAKER) { shHp.set (5200 * r * std::exp2 (t * 1.2), .9, sr); shLp.set (11500 * r * std::exp2 (t), .7, sr); }
        if (v == RIM) rimHp.set (380 * r * std::exp2 (t * .8), .7, sr);
        if (v == CLAP) { clBp.set (1050 * r * std::exp2 (t * 1.1), 1.6, sr); clHp.set (520 * r * std::exp2 (t * .8), .7, sr); }
    }
public:
    // keeps the loudness about equal when Bite and the conga's Tone change
    void level () { biteFix = std::tanh (2.6) / std::tanh (2.6 * std::exp2 (shape[RIM] * 2)); congaFix = std::tanh (1.35) / std::tanh (1.35 * std::exp2 (tone[CONGA] * 1.8)); if (shape[RIM] > 0) biteFix *= 1 - .25 * shape[RIM]; }
private:
    V vs[NV]; double sr = 48000, ratio[NV] = {1, 1, 1, 1, 1, 1, 1, 1}, fall[NV] = {}, decay[NV] = {1, 1, 1, 1, 1, 1, 1, 1}, tone[NV] = {}, shape[NV] = {}, seen[NV] = {1e9, 1e9, 1e9, 1e9, 1e9, 1e9, 1e9, 1e9}, cutFall = .99, toneDrift = 0, velDecay = 0, biteFix = 1, congaFix = 1; bool choke = true;
    Hat hat[2]; Svf shHp, shLp, clBp, clHp, tkBp, rimHp; Rng rng, drift;
};

// ================================================================== what is added to the kick
// Diep's model makes the kick. This adds a knock, a different shape of the fall, tone and rumble.
class KickExtra {
public:
    void setSampleRate (double s) { sr = s; clear (); }
    void clear () { std::memset (ln, 0, sizeof ln); w = 0; t = 1e9; lp = lp2 = z = zz = hpz = 0; for (double& d : damp) d = 0; vel = 0; gate = 1; }
    void hit (double v) { t = 0; vel = v; kp = 0; }
    void setup (const double* p) {
        shape = p[pShape + KICK] / 100; fall = 6.908 / p[pDecay + KICK]; knock = p[pKnock] / 100; hz = 49 * std::exp2 (p[pTune + KICK] / 12) * 3.3;
        const double tn = p[pTone + KICK] / 100; dark = tn < 0 ? 1 - std::exp (-2 * kPi * 9000 * std::pow (.013, -tn) / sr) : 1; air = tn > 0 ? 2.2 * tn : 0; airC = 1 - std::exp (-2 * kPi * 700 / sr);
        rumble = p[pRumble] / 100; rumbC = 1 - std::exp (-2 * kPi * p[pRumbTone] / sr); lowC = 1 - std::exp (-2 * kPi * 32 / sr); for (int i = 0; i < 3; i++) keep[i] = std::pow (10, -3 * kLen[i] / p[pRumbTime]);
    }
    // x = the kick; returns the kick, and the rumble separately. room = how far the kick is over (0..1).
    double tick (double x, double room, double& rum) {
        const double at = t / sr; t += 1;
        // Shape: right of the middle the kick first stays at full strength and falls later; left it falls faster
        if (shape > 0) gate = std::exp (fall * std::min (at, .16 * shape)); else if (shape < 0) gate = std::exp (fall * 1.8 * shape * at); else gate = 1;
        if (at < 8) x *= gate;
        if (knock > 0 && at < .25) { kp += 2 * kPi * hz * (1 + .5 * std::exp (-at * 120)) / sr; x += std::sin (kp) * knock * .55 * vel * std::exp (-at * 48) * std::min (1.0, at * 1500); }
        if (dark < 1) { lp += (x - lp) * dark; lp2 += (lp - lp2) * dark; x = lp2; } else if (air > 0) { lp += (x - lp) * airC; x += (x - lp) * air; }
        // Rumble: the kick in three long lines that feed each other, then only the lows of that, squeezed a little
        rum = 0;
        if (rumble > 0) {
            double o[3], sum = 0; for (int i = 0; i < 3; i++) { double r = w - kLen[i] * sr; if (r < 0) r += kN; const int k = (int)r; o[i] = ln[i][k & (kN - 1)]; damp[i] += (o[i] - damp[i]) * .35; o[i] = damp[i]; sum += o[i]; }
            for (int i = 0; i < 3; i++) ln[i][w] = (float)((o[i] - sum * 2 / 3) * keep[i] + x * .6);
            w = (w + 1) & (kN - 1); const double y = (o[0] + o[1] - o[2]) * .8;
            z += (y - z) * rumbC; zz += (z - zz) * rumbC; hpz += (zz - hpz) * lowC; rum = std::tanh ((zz - hpz) * 2.2) * rumble * rumble * .75 * room;
        }
        return x;
    }
private:
    static const int kN = 1 << 15; static constexpr double kLen[3] = {.0613, .0887, .1171};
    float ln[3][kN]; int w = 0; double sr = 48000, t = 1e9, shape = 0, fall = 10, knock = 0, hz = 160, dark = 1, air = 0, airC = .1, rumble = 0, rumbC = .01, lowC = .004, keep[3] = {}, damp[3] = {}, lp = 0, lp2 = 0, z = 0, zz = 0, hpz = 0, vel = 0, kp = 0, gate = 1;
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
    void setSampleRate (double s) { sr = s > 1000 ? s : 48000; kick.setSampleRate (sr); extra.setSampleRate (sr); voices.setSampleRate (sr); space.setSampleRate (sr); reset (); }
    void reset () {
        nq = 0; lastStep = -1; freePpq = 0; expected = -1e9; wasPlaying = false; duckEnv = kickEnv = 0; tops = 1; lim = 0; crL = crR = 0; crPh = 0; fL.clear (); fR.clear (); for (double& x : sendNow) x = -1; space.clear (); voices.clear (); kick.reset (); extra.clear (); smooth = false;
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
        voices.setup (p); voices.level (); extra.setup (p);
        kick.p[diep::pGate] = 1; kick.p[diep::pTune] = p[pTune + KICK]; kick.p[diep::pGlide] = 0; kick.p[diep::pDecay] = p[pDecay + KICK]; kick.p[diep::pVolume] = 0; kick.p[diep::pVelLevel] = p[pKickVel]; kick.p[diep::pAttack] = p[pAttack];
        kick.p[diep::pPunch] = p[pPunch]; kick.p[diep::pPunchTime] = p[pDive]; kick.p[diep::pSigh] = p[pSigh]; kick.p[diep::pClick] = p[pClick]; kick.p[diep::pClickTone] = p[pClickTone];
        kick.p[diep::pDrive] = p[pKickDrive]; kick.p[diep::pDirt] = 55; kick.p[diep::pSquash] = p[pKickDrive] * p[pSquash] / 100; kick.p[diep::pEdge] = p[pKickEdge]; kick.p[diep::pBias] = p[pBias]; kick.p[diep::pType] = p[pKickType];
        static const double times[8] = {1, 2, 3, 4, 5, 6, 8, 4 / 3.0}; space.target = std::min (2.6 * std::min (sr, 192000.0), times[(int)p[pEchoTime]] * stepLen);
        space.feedback = p[pFeedback] / 100; space.wobble = p[pWobble] / 100; space.size = p[pSize] / 100; space.prepare (p[pEchoTone]);
        static const double full[NV] = {.95, .44, .38, .38, .48, .70, .60, .52};       // balance of the voices at Level 70 %
        double tl[NV], ts[NV]; for (int v = 0; v < NV; v++) { tl[v] = full[v] * sq (p[pLevel + v] / 70); ts[v] = sq (p[pSend + v] / 100) * 1.4; }
        const double tVol = p[pVolume] <= -39.9 ? 0 : std::pow (10, p[pVolume] / 20), tEcho = sq (p[pEchoLevel] / 100) * 2.6, tCh = sq (p[pChamber] / 100) * 2.2, tDust = p[pDust] / 100, glue = p[pGlue] / 100, width = p[pWidth] / 100;
        const double sm = smooth ? 1 - std::exp (-1 / (.008 * sr)) : 1; smooth = true;
        kickFall = std::exp (-1 / (.05 * sr));
        const double duckFall = std::exp (-1 / (p[pDuckTime] / 1000 * .45 * sr)), duckAmt = p[pDuck] / 100;
        const double drive = 1 + 2.2 * glue * glue, back = 1 / (1 + .55 * (drive - 1)), limRel = std::exp (-1 / (.1 * sr));
        // Filter: left of the middle a low-pass, right of it a high-pass, for everything but the kick
        const double f = p[pFilter]; const int mode = f < -1.5 ? -1 : f > 1.5 ? 1 : 0; const double hz = mode < 0 ? 18000 * std::pow (.008, -f / 100) : 25 * std::pow (260, f / 100), q = .7 + 6 * sq (p[pReso] / 100);
        fL.set (hz, q, sr); fR.set (hz, q, sr);
        const double crunch = p[pCrunch] / 100, crStep = std::min (1.0, (48000 * std::pow (.12, crunch)) / sr), crBits = std::exp2 (15 - 9.5 * crunch);
        const double tTops = p[pTops] <= -23.9 ? 0 : std::pow (10, p[pTops] / 20);
        for (int k = 0; k < NV; k++) { const double at = p[pPan + k] / 100 * width; panL[k] = 1 - std::max (0.0, at); panR[k] = 1 + std::min (0.0, at); }

        for (int done = 0; done < n;) {
            // the kick works in runs of samples; cut a run where the next trigger falls
            int run = std::min (n - done, (int)kRun);
            for (int k = 0; k < nq;) if (q_[k].delay <= 0) { play (q_[k]); q_[k] = q_[--nq]; } else { run = std::min (run, q_[k].delay); k++; }
            for (int k = 0; k < nq; k++) q_[k].delay -= run;
            kick.process (kb, run);
            for (int i = 0; i < run; i++) {
                double o[NV], rum; voices.tick (o); o[KICK] = extra.tick (kb[i], 1 - std::min (1.0, kickEnv * 1.2), rum); kickEnv *= kickFall; double l = 0, r = 0, send = 0;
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
                duckEnv *= duckFall; const double g = 1 - duckAmt * std::min (1.0, duckEnv); duckNow += (g - duckNow) * duckSm; tops += (tTops - tops) * sm; l *= duckNow * tops; r *= duckNow * tops;
                rum *= lev[KICK]; l += o[KICK] * panL[KICK] + rum; r += o[KICK] * panR[KICK] + rum;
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
            if (heard) { kick.noteOff (31, 0); kick.noteOn (31, t.vel, 0); extra.hit (t.vel); kickEnv = 1; }
            return;
        }
        sendNow[t.voice] = t.send; voices.trigger (t.voice, t.vel, t.variant);
        duckSm = 1 - std::exp (-1 / (.0015 * sr));
    }
    static const int kQ = 128, kRun = 64;
    diep::Engine kick; KickExtra extra; Voices voices; Space space; Rng rng; Svf fL, fR; Q q_[kQ]; int nq = 0; float kb[kRun];
    double sr = 48000, freePpq = 0, expected = -1e9; long long lastStep = -1; bool wasPlaying = false, smooth = false;
    double lev[NV] = {}, snd[NV] = {}, sendNow[NV], panL[NV], panR[NV], ec = 0, ch = 0, vol = 0, duckEnv = 0, kickEnv = 0, kickFall = .999, tops = 1, duckNow = 1, duckSm = .015, lim = 0, crL = 0, crR = 0, crPh = 0, dustLp = 0, dustHp = 0, crackle = 0;
};
} // namespace kelder
