// Veldwerk - synthetic stereo field recordings (header only, no dependencies)
//
// VERSION 2. Up to 1.3 most sounds were coloured noise with a moving level. Now every sound is built
// from how the real thing is made, and tuned against recordings of the real thing:
//   rain      single drops, each a short burst through the resonance of what it lands on (leaf, soil,
//             stone, or water with the bubble it leaves). The nearest are heard one by one; farther
//             off there are too many, and they set a handful of resonances ringing at random moments;
//             beyond that the rain is a dull wash. Things the rain hits, and gutters that drip.
//   stream    the steady rush of water over stones, with the colour measured on a real river, and
//             on top of it a few hundred small bubbles a second from four little cascades. A bubble
//             (van den Doel 2005) is a sine whose pitch follows from its size, which dies out faster
//             the smaller it is and rises in pitch as the bubble nears the surface.
//   surf      waves that swell, break with a soft thump and a roar that brightens, fizz up the beach
//             as foam and drag the shingle back, breaking along the shore from one side to the other
//   wind      gusts that travel across five patches of vegetation; loudness and brightness follow the
//             wind speed steeply; the leaves flutter and tick, reeds clatter
//   crickets  field crickets that chirp and wood crickets that purr, with the pulse rates, crescendo
//             and falling pitch of real song; close by and as a far chorus
//   rustling  an animal in the leaf litter: hops and scurries, each a swish of leaves with crackles
//   thunder   claps and peals from different directions that get duller and softer; rough, never smooth
//   traffic   the road noise of the tyres (a hump around 1 kHz with a few singing tones of the tread),
//             the low tone of the engine with Doppler shift, a rough road, spray when it rains; cars,
//             lorries and scooters. The hum of a town is the same vehicles far away, one after another.
//   aircraft  jets and propeller planes: a roar with the low drone of the engines in it, and the
//             slowly sweeping colour of the reflection from the ground
// The models were tuned against real recordings (the ESC-50 set and others) with a pretrained sound
// recognition model as the judge. No recording is used in the engine itself: everything is computed.
//
// Everything runs sample by sample. Short events (a drop, a bubble, a crackle) are "grains": small
// resonators that ring out. They, and the longer events, are written into a stereo ring buffer at
// their arrival time in each microphone, so time differences between the microphones cost nothing.
//
// SIGNAL FLOW
//   grains, crickets, thunder, traffic, aircraft, waves, rustling, wind in the leaves
//           --> microphone model (time and level difference, air absorption, distance)
//           --> dry ring + reverb send      beds (air, far traffic, wind, rain, stream rush, surf) --+
//   reverb send --> slap taps + 8-line reverb --------------------------------------------------------+
//                                                        recorder hiss, wind on the capsules, handling --+
//   --> 35 Hz rumble filter --> compressor --> gain --> tone tilt --> width --> soft clip --> out
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>
#if defined(__SSE2__) && !defined(VELDWERK_NO_FTZ)
#include <xmmintrin.h>
#endif

// Inspection hooks for the browser test page. They only read state and keep a small event log;
// they compile to nothing unless VELDWERK_INSPECT is defined, so the plug-in is unchanged.
#ifdef VELDWERK_INSPECT
#define VW_LOG(kind, az, dist) logEvent ((kind), (az), (dist))
#else
#define VW_LOG(kind, az, dist) ((void)0)
#endif
namespace veldwerk {

static const float kPi = 3.14159265f, kTwoPi = 6.2831853f;
static inline float clampf (float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
static inline float clamp01 (float x) { return clampf (x, 0.f, 1.f); }
// Web Audio gives the Q of its low- and high-pass filters in decibels; this converts it to a plain Q.
static inline float qdB (float q) { return std::pow (10.f, q / 20.f); }
// Soft clipper shaped like tanh (Pade approximation, within 2.5 %), without a call into the maths library.
static inline float softClip (float x) {
    if (x > 3.f) return 1.f;
    if (x < -3.f) return -1.f;
    const float x2 = x * x; return x * (27.f + x2) / (27.f + 9.f * x2);
}

// ---------------------------------------------------------------------------------------------
// SCENES
// ---------------------------------------------------------------------------------------------
enum WaterType { W_STREAM = 0, W_DRIPS, W_SURF };
struct SceneDef {
    const char* name;
    float wind, rain, water, life, human, space;   // the scene's own amounts: what the knobs give at 50 %
    int water_type;
    float leaf;          // centre of the leaf / reed hiss in the wind, Hz
    float rt;            // reverb time, seconds
    float bed;           // level of the air tone
    bool thunder, slap;  // thunder in heavy rain; hard walls that give short echoes
    int chirpers, trillers, farCrickets, rustles;
    float hum, car, carD0, carD1, carV0, carV1, plane;   // human activity: rates, how far away cars pass (m) and how fast (m/s)
    float veg;           // how leafy the wind is: 1 = forest, 0 = bare ground (only the low rush)
    float reeds;         // dry stalks that clatter in gusts
    float dry;           // leaf litter: 1 = crisp and bright, 0 = damp and dull
    float sLeaf, sSoft, sHard, sWater;   // what the rain falls on (shares that add up to 1)
    int objects;         // man-made things for the rain to hit and drip from: 0 none, 1 garden, 2 farm, 3 city
};
static const int kScenes = 6;
static const SceneDef kScene[kScenes] = {
    // name      wind  rain  water life  human space water     leaf   rt   bed   thund  slap  ch tr far rs  hum   car  carDist   carSpeed plane veg   reeds dry   leaf  soft  hard  water obj
    {"Forest",   .25f, 0.f,  .18f, .80f, .08f, .55f, W_STREAM, 4200, 1.7f, 1.0f, false, false, 1, 0, 2, 3, .15f, 0.f, 150, 300, 17, 25, 1.0f, 1.0f, 0.f,  .80f, .60f, .30f, .02f, .08f, 0},
    {"Rain",     .30f, .70f, .30f, .30f, .25f, .30f, W_DRIPS,  5200, 0.7f, 1.0f, true,  false, 0, 0, 0, 1, .40f, 1.f,  15,  45,  9, 14, 0.5f, .80f, 0.f,  .15f, .45f, .20f, .20f, .15f, 1},
    {"Pond",     .12f, 0.f,  .12f, .75f, .06f, .35f, W_STREAM, 3000, 0.9f, 0.6f, false, false, 3, 3, 6, 2, .30f, .4f, 200, 400, 17, 25, 0.6f, .50f, .5f,  .50f, .20f, .25f, 0.f,  .55f, 0},
    {"Beach",    .50f, 0.f,  .80f, .45f, .08f, .15f, W_SURF,   6500, 0.5f, 1.2f, false, false, 0, 0, 0, 0, .10f, 0.f, 200, 400, 17, 25, 1.0f, .15f, .2f,  .50f, .05f, .45f, .30f, .20f, 0},
    {"Polder",   .58f, 0.f,  .10f, .55f, .35f, .12f, W_STREAM, 5600, 0.4f, 1.0f, false, false, 1, 0, 3, 1, .80f, .5f, 250, 500, 20, 28, 1.2f, .35f, 1.f,  .60f, .20f, .45f, .05f, .30f, 2},
    {"City",     .14f, 0.f,  0.f,  .38f, .80f, .70f, W_DRIPS,  3800, 1.2f, 1.3f, false, true,  0, 0, 0, 0, 1.2f, 1.6f,  6,  25,  8, 14, 1.4f, .25f, 0.f,  .50f, .10f, .05f, .60f, .25f, 3},
};

// What the knobs control. Wind .. Reverb are relative to the scene: 50 % is the scene's own amount.
struct Params {
    int   scene = 0;
    float wind = .5f, rain = .5f, water = .5f, life = .5f, human = .5f, space = .5f;
    float width = .5f;        // 50 % = the natural image of the microphone pair, 0 = mono, 100 = twice as wide
    float mic = .17f;         // microphone spacing in metres (2 cm .. 2 m)
    float distance = .5f;     // 50 % = sources as placed; 0 = ten times closer, 100 = ten times farther
    float drift = .3f;        // how far weather and activity wander around the knob settings, over minutes
    float busy = .5f;         // how often events happen: 50 % = as designed, 0 = a quarter as often, 100 = four times as often
    float hiss = .35f;        // recorder noise: preamp hiss and wind buffeting on the capsules
    float tone = .5f;         // tilt: dark <-> bright, 50 % = neutral
    float gain = .55f;        // input gain of the recorder
    int   seed = 1;
    bool  transport = false;  // false: always running; true: only while the host's transport plays
};
// Knob 0..1 to amount 0..1, with 50 % = the scene's value s.
static inline float sceneRel (float knob, float s) {
    knob = clamp01 (knob);
    return knob <= .5f ? s * 2.f * knob : s + (1.f - s) * (2.f * knob - 1.f);
}

// ---------------------------------------------------------------------------------------------
// BUILDING BLOCKS
// ---------------------------------------------------------------------------------------------
struct Rng {   // xorshift32
    uint32_t s = 0x12345678u;
    void seed (uint32_t v) { s = v ? v : 0x9E3779B9u; for (int i = 0; i < 8; i++) next (); }
    inline uint32_t next () { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    inline float uni () { return (next () >> 8) * (1.0f / 16777216.0f); }
    inline float bi () { return uni () * 2.f - 1.f; }
    inline float R (float a, float b) { return a + (b - a) * uni (); }
    inline int RI (int a, int b) { return a + (int)(uni () * (b - a + 1)); }       // a .. b inclusive
    inline float expR (float a, float b) { return a * std::pow (b / a, uni ()); }   // even on a log scale
    inline float gauss () { float u = std::max (1e-9f, uni ()), v = uni (); return std::sqrt (-2.f * std::log (u)) * std::cos (kTwoPi * v); }
    inline float tri () { return (uni () + uni () + uni () - 1.5f) * 2.f; }         // cheap, roughly normal, unit variance
    inline float white () { return bi () * .433f; }                                  // white noise with an RMS of 0.25
};
// Pink noise (Paul Kellet's filter).
struct Pink {
    float b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    inline float tick (float x) {
        b0 = .99886f * b0 + x * .0555179f; b1 = .99332f * b1 + x * .0750759f; b2 = .969f * b2 + x * .153852f;
        b3 = .8665f * b3 + x * .3104856f; b4 = .55f * b4 + x * .5329522f; b5 = -.7616f * b5 - x * .016898f;
        float y = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + x * .5362f) * .11f; b6 = x * .115926f; return y;
    }
};
// State variable filter (topology preserving): low-, band- and high-pass at once, safe to retune live.
struct SVF {
    float ic1 = 0, ic2 = 0, a1 = 0, a2 = 0, a3 = 0, k = 1;
    void set (float fc, float q, float sr) {
        fc = clampf (fc, 10.f, sr * .45f);
        float g = std::tan (kPi * fc / sr); k = 1.f / q;
        a1 = 1.f / (1.f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline void tick (float x, float& lp, float& bp, float& hp) {
        float v3 = x - ic2, v1 = a1 * ic1 + a2 * v3, v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.f * v1 - ic1; ic2 = 2.f * v2 - ic2; lp = v2; bp = v1; hp = x - k * v1 - v2;
    }
    inline float lp (float x) { float a, b, c; tick (x, a, b, c); return a; }
    inline float hp (float x) { float a, b, c; tick (x, a, b, c); return c; }
    inline float bpn (float x) { float a, b, c; tick (x, a, b, c); return b * k; }   // band-pass with 0 dB peak
};
// Two one-pole low-passes in a row (12 dB per octave), for rumbles.
struct LP2 {
    float z1 = 0, z2 = 0, k = .1f, norm = 1;
    // norm brings white noise of unit variance back to unit variance after the filter
    void set (float fc, float sr) { k = 1.f - std::exp (-kTwoPi * std::min (fc, sr * .45f) / sr); const float a = 1.f - k, d = 2.f - k; norm = 1.f / std::sqrt (k * (1.f + a * a) / (d * d * d)); }
    inline float tick (float x) { z1 += k * (x - z1); z2 += k * (z1 - z2); return z2; }
};

// The microphone model for one fixed source: arrival-time difference from the spacing, level
// difference, air absorption, 1/distance loss, a reverb send that grows with distance, and four
// scattered reflections (darker copies from random directions, 21-103 ms later).
struct Place {
    int dL = 0, dR = 0;
    float gl = 0, gr = 0, g = 0, send = 0;
    SVF air;
    float rk = .22f, rz = 0, rscale = 0;
    int nr = 0, rL[4] = {0, 0, 0, 0}, rR[4] = {0, 0, 0, 0};
    float rgl[4] = {0, 0, 0, 0}, rgr[4] = {0, 0, 0, 0};
};

// A grain: one small sound that rings out. It is a two-pole resonator (its response to a tap is a
// decaying sine) driven by a short burst of noise, or simply set ringing.
//   tap      something hit: the burst is the impact, the resonator the thing that was hit
//   bubble   set ringing with no burst, and its pitch may rise while it rings
struct Grain {
    float y1 = 0, y2 = 0, a1 = 0, a2 = 0;     // y = a1*y1 - a2*y2 + x
    float exc = 0, excDec = 0;                 // level of the noise burst and its decay per sample
    float lp = 0, lpK = 1;                     // one-pole low-pass on the output: distance, soft materials
    float gl = 0, gr = 0, send = 0;            // to the left and right ring and to the reverb
    float w = 0, r = 0, dw = 0;                // bubbles: angle per sample, pole radius, rise of the angle per 16 samples
    int offL = 0, offR = 0, n = 0, len = 0, wait = 0;
};

// A cricket. Chirpers (field crickets) sing chirps of three or four pulses, each louder than the one
// before; trillers (wood crickets) purr in long trills. Within a pulse the pitch falls a little.
enum { CR_CHIRP = 0, CR_TRILL };
struct Cricket {
    Place pl; float az = 0, dist = 5, level = .35f; int kind = CR_CHIRP; bool far = false;
    float hz = 4700, period = .034f, chirpPeriod = .33f; int nPulse = 4;
    int state = 0, wait = 0, pulsesLeft = 0, chirpsLeft = 0, pulseIdx = 0, pi = 0, plen = 1;
    float oc = 1, os = 0, cw = 1, sw = 0;      // the carrier: a rotating pair (cos, sin)
    float ec = 1, es = 0, ecw = 1, esw = 0;    // the pulse's envelope: half a turn of a slow rotation
    bool rising = true;
    float pamp = 0, chz = 4700, g = 0, gT = 0, mood = 1.6f;
    bool sounding = false;
};
// An animal that rustles now and then (only where it is and when it moves; the sound itself is a RustleJob).
struct Ind { float az = 0, dist = 5, mood = 1.6f, interval = 10, level = 1; double busy = 0, boost = 0; };

// One patch of vegetation in the wind.
struct WindPatch { float pan = 0, gl = .7f, gr = .7f; int dL = 0, dR = 0; float delay = 0, delayT = 0, turb = 0, turb2 = 0, v = .4f, amp = 0, band = 1, q = .7f, shot = 0; SVF bp; Pink pk; };
// One small cascade of a stream: it makes bubbles in its own range of sizes, surging irregularly.
struct Cascade { float pan = 0, fLo = 500, fHi = 2000, rate = 60, gHz = 4, gPh = 0, depth = .6f, slow = 0, level = 1, rateNow = 0, count = 1, gur = 1; };
// Something the rain hits: two resonances that ring together.
struct RainObject { float pan = 0, f1 = 500, f2 = 1200, q1 = 5, q2 = 4, burst = .0004f, level = 1; };
// A place where water drips at its own steady pace.
struct Dripper { float pan = 0, f = 1500, q = 1, period = 1, level = 1, thresh = 0; int kind = 0, count = 0; };
// One clap or peal of a thunder.
struct Peal { int start = 0, atk = 1, life = 0; float dec = 1, env = 0, amp = 0, gl = .7f, gr = .7f, send = .5f; LP2 f; };
struct Thunder { bool on = false; int t = 0, len = 0, np = 0, amN = 1; Peal p[20]; LP2 rum; float rumA = 0, am = 1, amT = 1, total = 10, rough = 0, rg = 1; };
// A vehicle passing on a road.
struct Pass {
    bool on = false, far = false; int t = 0, len = 0, kind = 0;
    float v = 14, d0 = 40, dir = 1, road = 0, t0 = 5, lvl = .1f, tyreHz = 950, tyreLvl = 1, rumble = 1, fFire = 70, engAmp = .3f, wet = 0;
    Pink pk; SVF tyre, air, wetBp, tread[3]; float rz = 0, rk = .02f, treadHz[3] = {500, 900, 1400}, treadLvl[3] = {0, 0, 0};
    float ec = 1, es = 0, cw = 1, sw = 0, h2 = .25f, h3 = .1f, lump = 0, rough = 0, rg = 1;   // the engine: a low tone (rotating pair) with weak overtones
    float g = 0, gW = 0, gl = .7f, gr = .7f, send = .2f; int dL = 0, dR = 0;
};
// An aircraft passing over: a jet or a propeller plane.
static const int kPlaneComb = 2048;
struct Plane {
    bool on = false; int t = 0, len = 0, kind = 0, cpos = 0;
    float v = 200, H = 5000, y0 = 1000, dir = 1, az0 = 0, lvl = .1f, f0 = 90;
    Pink pkS, pkL, pkR; SVF lpL, lpR; LP2 roar;
    float ec = 1, es = 0, cw = 1, sw = 0, h[4] = {1, .5f, .3f, .1f}, toneG = 0;      // the drone of engines or propeller: a low tone and its overtones
    float sc1 = 0, sc2 = 0, sc3 = 0, g = 0, gl = .7f, gr = .7f, dly = 100, flut = 1, flutPh = 0;
    float combL[kPlaneComb], combR[kPlaneComb];
};
// One stretch of a breaking wave.
struct WaveSeg {
    bool on = false; int t = 0, len = 0, wait = 0;
    float A = 0, P = 3, dur = 8, tcD = 1.5f, tcF = 1.5f, pan0 = 0, pan1 = 0, boom = 0, lpMul = 1;
    Pink pk; SVF rush, back, foam; LP2 thump; float shot = 0;
    float g = 0, gB = 0, gF = 0, gBoom = 0, gl = .7f, gr = .7f, pebP = 0, pan = 0; int dL = 0, dR = 0;
};
// An animal moving through leaf litter: a few hops or a scurry, each a swish of leaves with crackles in it.
struct RustleJob {
    bool on = false, inMove = false; float pan = 0, dpan = 0, level = 1, lpHz = 0, send = .2f, fLo = 2000, fHi = 6000, peak = 300;
    int movesLeft = 0, t = 0, moveLen = 1, gap = 0, kind = 0, flN = 1, dL = 0, dR = 0;
    Pink pk; SVF bp; float fl = 1, flT = 1, gl = .7f, gr = .7f, lpZ = 0, lpK = 1;      // the swish of the leaves being pushed aside
};
// A bump on the recorder (only from pad 43).
struct Handling { bool on = false; int t = 0, len = 0, nb = 0; float gain = 1, at[3] = {0, 0, 0}, z = 0, k = .01f; };

// Reverb: eight feedback delay lines (Householder mixing, damping in the loop), decay set by the scene.
struct FDN {
    static const int N = 8;
    std::vector<float> buf[N]; int len[N] = {0}, idx[N] = {0}; float g[N] = {0}, lp[N] = {0};
    float damp = .45f, out = 1;
    void setup (float sr, float rt) {
        static const int base[N] = {1117, 1373, 1621, 1871, 2141, 2393, 2659, 2909};   // prime lengths at 44.1 kHz
        for (int i = 0; i < N; i++) {
            len[i] = std::max (8, (int)(base[i] * sr / 44100.f));
            buf[i].assign (len[i], 0.f); idx[i] = 0; lp[i] = 0;
            g[i] = std::pow (10.f, -3.f * len[i] / (rt * sr));                         // -60 dB after rt seconds
        }
    }
    inline void tick (float in, float& l, float& r) {
        float sum = 0;
        for (int i = 0; i < N; i++) { lp[i] += damp * (buf[i][idx[i]] - lp[i]); sum += lp[i]; }
        sum *= 2.f / N;
        l = r = 0;
        for (int i = 0; i < N; i++) {
            buf[i][idx[i]] = in + g[i] * (lp[i] - sum) + 1e-20f;
            if (++idx[i] >= len[i]) idx[i] = 0;
            if (i & 1) r += lp[i]; else l += lp[i];
        }
        l *= out; r *= out;
    }
};

// ---------------------------------------------------------------------------------------------
// ENGINE
// ---------------------------------------------------------------------------------------------
class Engine {
public:
    Params p;
    float sr = 44100.f;

    Engine () {
        L.assign (kRing, 0.f); Rr.assign (kRing, 0.f); S.assign (kRing, 0.f);
        slapHist.assign (kSlap, 0.f); preBufL.assign (kPre, 0.f); preBufR.assign (kPre, 0.f);
        for (int i = 0; i < kScenes; i++) revScale[i] = 1.f;
    }
    // Not real-time: allocates the reverb and measures its level for every scene.
    void setSampleRate (double s) {
        sr = (float)s;
        for (int i = 0; i < kScenes; i++) revScale[i] = measureReverb (kScene[i].rt);
        built = false;
    }
    void reset () { built = false; runG = 0; }
    // MIDI pads: 36 thunder, 37 vehicle, 38 aircraft, 39 drip close by, 40 gust, 41 wave, 42 rustle close by, 43 handling noise.
    void noteOn (int note, float velocity, int offset) { if (nq < kQ && note >= 36 && note <= 43) q[nq++] = {offset, note - 36, clamp01 (velocity)}; }

    // Render n samples. hostPlaying matters only when p.transport is set.
    void process (float* outL, float* outR, int n, bool hostPlaying) {
#if defined(__SSE2__) && !defined(VELDWERK_NO_FTZ)
        // Treat denormal numbers as zero while rendering: filters that ring out would otherwise slow the processor down.
        const unsigned int csr = _mm_getcsr (); _mm_setcsr (csr | 0x8040);
#endif
        if (!built) build ();
        const bool runWanted = !p.transport || hostPlaying;
        for (int i = 0; i < n; i++) {
            runG += ((runWanted ? 1.f : 0.f) - runG) * k300s;                     // fade in and out over about a second
            if (!runWanted && runG < 1e-4f) { outL[i] = outR[i] = 0.f; continue; }   // stopped: hold everything
            // a new scene or seed: fade out, rebuild, fade in
            if (p.scene != builtScene || p.seed != builtSeed) switching = true;
            sessG += ((switching ? 0.f : 1.f) - sessG) * (switching ? k20s : k400s);
            if (switching && sessG < 1e-3f) { build (); switching = false; }
            for (int k = 0; k < nq;) { if (q[k].offset <= 0) { pad (q[k].pad, q[k].vel); q[k] = q[--nq]; } else { q[k].offset--; k++; } }
            if (--tickCount <= 0) { tick (); tickCount = tickS; }
            if (--ctlCount <= 0) { control (); ctlCount = kCtl; }
            renderSample (outL[i], outR[i]);
        }
#if defined(__SSE2__) && !defined(VELDWERK_NO_FTZ)
        _mm_setcsr (csr);
#endif
    }

#ifdef VELDWERK_INSPECT
    // ---- for the browser test page (read-only)
    enum { EV_RUSTLE = 2, EV_THUNDER, EV_CAR, EV_PLANE, EV_WAVE, EV_HANDLING, EV_DRIP, EV_GUST };   // 0 and 1 were dog and bell
    struct LogEntry { double t; int kind; float az, dist; };
    LogEntry evlog[32]; int evCount = 0;
    void logEvent (int kind, float az, float dist) { evlog[evCount & 31] = {now, kind, az, dist}; evCount++; }
    // weather and activity as the engine hears them right now
    void inspectState (float* o) const {
        o[0] = wE; o[1] = rE; o[2] = waE; o[3] = lifeE; o[4] = humE; o[5] = spE; o[6] = gust; o[7] = act; o[8] = lifeNow;
        o[9] = (float)now; o[10] = (float)activeVoices (); o[11] = (float)activeTicks (); o[12] = (float)builtScene; o[13] = waterAz; o[14] = roadAz; o[15] = distMul;
    }
    // sources on the map: kind (0 rustle, 3 cricket), azimuth, distance, how active (0..1)
    int inspectSources (float* o, int max) const {
        int n = 0;
        for (int i = 0; i < nind && n < max; i++, n++) { o[n * 4] = 0.f; o[n * 4 + 1] = ind[i].az; o[n * 4 + 2] = ind[i].dist * distMul; o[n * 4 + 3] = now < ind[i].busy ? 1.f : 0.f; }
        for (int i = 0; i < ncr && n < max; i++, n++) { o[n * 4] = 3.f; o[n * 4 + 1] = cr[i].az; o[n * 4 + 2] = cr[i].dist * distMul; o[n * 4 + 3] = cr[i].sounding ? 1.f : cr[i].g * .3f; }
        return n;
    }
#endif
    // ---- for tests
    int activeVoices () const {
        int c = 0;
        for (auto& v : thunder) c += v.on;
        for (auto& v : pass) c += v.on;
        for (auto& v : plane) c += v.on;
        for (auto& v : wave) c += v.on;
        for (auto& v : rustle) c += v.on;
        return c + handling.on;
    }
    int activeTicks () const { return nActive; }
    int eventsFired = 0;

private:
    static const int kRing = 1 << 16, kMask = kRing - 1;      // 0.68 s at 96 kHz: enough for reflections and time differences
    static const int kSlap = 32768, kPre = 8192, kCtl = 32;
    static const int kGrains = 256, kCrickets = 12, kInds = 6, kQ = 32, kPatches = 5, kCasc = 4, kDrip = 6, kObj = 6, kPass = 7, kPlanes = 2, kWaves = 12, kRustle = 3, kHist = 64;
    std::vector<float> L, Rr, S;           // dry left, dry right, reverb send; written ahead, read at pos
    int pos = 0;
    Rng rng, prng;                          // events and noise / where things are
    const SceneDef* sc = &kScene[0];
    bool built = false, switching = false; int builtScene = -1, builtSeed = -1;
    float runG = 0, sessG = 0;
    double now = 0;                         // seconds since the scene started
    int tickCount = 0, tickS = 8820, ctlCount = 0;
    // smoothing coefficients: k..s per sample, kc.. per control step (32 samples)
    float k20s = 0, k300s = 0, k400s = 0, kc50 = 0, kc300 = 0, kc500 = 0, kc1s = 0, kc2s = 0, kDetA = 0, kDetR = 0, kCg = 0;
    // ---- grains
    Grain grains[kGrains]; int active[kGrains], freeList[kGrains]; int nActive = 0, nFree = 0;
    // ---- sources
    Cricket cr[kCrickets]; int ncr = 0;
    Ind ind[kInds]; int nind = 0;
    WindPatch patch[kPatches];
    Cascade casc[kCasc];
    RainObject obj[kObj]; int nobj = 0;
    Dripper drip[kDrip]; int ndrip = 0;
    Thunder thunder[2]; Pass pass[kPass]; Plane plane[kPlanes]; WaveSeg wave[kWaves]; RustleJob rustle[kRustle]; Handling handling;
    float waterAz = 0, roadAz = 0, roadAz2 = 0;
    // ---- weather and behaviour (slow random walks, every 0.2 s)
    float gust = .45f, gustSlow = 0, gustHist[kHist], dir = 1, travel = 2.5f, act = .5f; int histPos = 0;
    float drW = 0, drR = 0, drWa = 0, drL = 0, drH = 0;      // slow drift, -1 .. 1
    float wE = 0, rE = 0, waE = 0, lifeE = 0, humE = 0, spE = 0, lifeNow = 0, distMul = 1, mic = .17f, busyMul = 1;
    double waveNext = 1; float setPh = 0;
    // ---- wind
    float windPow = 0, wBody[2] = {0, 0}, wF[2] = {300, 300}, chanV[2] = {.4f, .4f}, v3mean = 0, hissGain = .1f, sparkle = .3f;
    uint32_t shotThresh = 0, fzThresh = 0; float shotDec = .99f, shotMean = .6f, fzDec = .99f, fzMean = .6f;
    Pink pkWindS, pkWind[2], pkBuf[2]; SVF wLp[2], wHp[2], bufLp[2];
    float bufG[2] = {0, 0}, bufFl[2] = {0, 0};
    float nLeaf = 1, rLeaf = 0, nReed = 1, rReed = 0;
    // ---- rain
    float rainG = 0, rainGT = 0, rwG = 0, rwT = 0, rlG = 0, rlT = 0, washMod[2] = {1, 1}, washWalk[2] = {0, 0};
    Pink pkWash[2], pkRain[2]; SVF washHp[2], washLp[2], rlLp[2];
    float nPat = 1, rPat = 0, nObj = 1, rObj = 0, nTrickle = 1, rTrickle = 0, dripLevel = 0, dripSpeed = 1, tricklePan = 0;
    // rain a little farther off: too many drops to follow one by one. A handful of resonances (the
    // surfaces of the scene), each set ringing by drops at random moments.
    static const int kBank = 6;
    float bkA1[kBank], bkA2[kBank], bkIn[kBank], bkL1[kBank], bkL2[kBank], bkR1[kBank], bkR2[kBank], bkXl[kBank], bkXr[kBank];
    uint32_t bankThresh = 0; float bankAmp = 0, dropAmp = 0, dripAmp = .05f, rainWalk = 0, rainFl = 1;
    // ---- water
    float waterG = 0, waterGT = 0, streamG = 0, streamT = 0, streamPL = .7f, streamPR = .7f, streamGain = 1, streamLp = 0, streamSend = .3f, streamSpread = .4f, streamCentre = 0;
    float nMicro = 1, rMicro = 0;

    // the body of the stream: the steady rush of water over stones (too many tiny bubbles to tell apart),
    // as noise with the colour measured on a real river
    Pink pkStream[2]; SVF stHp[2]; float stLpZ[2] = {0, 0}, stLpK = .5f, stMod[2] = {1, 1}, stWalk[2] = {0, 0};
    float surfG = 0, surfT = 0, swellPh = 0, swellPeriod = 8, swellL = .5f, swellR = .5f;
    Pink pkSurf[2]; SVF surfMid[2];
    // ---- air, town hum, recorder
    Pink pkBedS, pkBed[2], pkHum2[2];
    SVF bedXl, bedXh[2], bedLp[2], humBp[2], hissHp[2];
    float bedG = 0, bedT = 0, bedWalk = 0, humG = 0, humT = 0, humPL = .7f, humPR = .7f, humMod[2] = {1, 1}, humWalk[2] = {0, 0}, humLpZ[2] = {0, 0}, humLpK = .2f;

    float hissG = 0, hissT = 0, xf = 1000, xfT = 1000;
    // ---- reverb
    FDN fdn; float revScale[kScenes]; float revG = 0, revT = 0;
    std::vector<float> slapHist, preBufL, preBufR; int slapPos = 0, prePos = 0, preL = 400, preR = 600;
    int slapTapL[6], slapTapR[6]; float slapGL[6], slapGR[6]; bool slapOn = false;
    // ---- master
    SVF hpL, hpR; float cdet = 0, cg = 1, cgT = 1, volG = 0, toneL = 0, toneR = 0, toneK = 0, toneHi = 1, toneLo = 1, sideG = .5f; bool toneOn = false;
    float dirIn = 0;                        // handling noise goes straight into the recorder
    struct Q { int offset, pad; float vel; } q[kQ]; int nq = 0;

    inline float kTc (float sec) const { return 1.f - std::exp (-1.f / (sec * sr)); }
    inline float kcOf (float sec) const { return 1.f - std::exp (-(float)kCtl / (sec * sr)); }

    // ----------------------------------------------------------------------------------------
    // building a scene
    // ----------------------------------------------------------------------------------------
    float measureReverb (float rt) {
        // A convolution reverb in a browser is normalised; its energy then grows with the length of the
        // impulse response (about 1.56e-6 per sample). Match that by measuring ours.
        FDN f; f.setup (sr, rt); f.out = 1;
        const int n = (int)((rt * 1.3f + .05f) * sr);
        double e = 0; float l, r;
        for (int i = 0; i < n * 2; i++) { f.tick (i == 0 ? 1.f : 0.f, l, r); e += (double)l * l; }
        const double target = n * 1.5625e-6;
        return e > 1e-12 ? (float)std::sqrt (target / e) : 1.f;
    }
    void build () {
        builtScene = std::max (0, std::min (kScenes - 1, p.scene)); builtSeed = p.seed; sc = &kScene[builtScene];
        k20s = kTc (.02f); k300s = kTc (.3f); k400s = kTc (.4f);
        kc50 = kcOf (.05f); kc300 = kcOf (.3f); kc500 = kcOf (.5f); kc1s = kcOf (1.f); kc2s = kcOf (2.f);
        kDetA = kTc (.004f); kDetR = kTc (.3f); kCg = kTc (.0015f);
        tickS = (int)(.2f * sr); tickCount = 1; ctlCount = 1;
        std::fill (L.begin (), L.end (), 0.f); std::fill (Rr.begin (), Rr.end (), 0.f); std::fill (S.begin (), S.end (), 0.f);
        std::fill (slapHist.begin (), slapHist.end (), 0.f); std::fill (preBufL.begin (), preBufL.end (), 0.f); std::fill (preBufR.begin (), preBufR.end (), 0.f);
        nActive = 0; nFree = kGrains; for (int i = 0; i < kGrains; i++) freeList[i] = kGrains - 1 - i;
        for (auto& v : thunder) v.on = false;
        for (auto& v : pass) v.on = false;
        for (auto& v : plane) v.on = false;
        for (auto& v : wave) v.on = false;
        for (auto& v : rustle) v.on = false;
        handling.on = false;
        now = 0; waveNext = 1; nq = 0;
        prng.seed ((uint32_t)(p.seed * 7919 + builtScene * 104729 + 17));
        rng.seed ((uint32_t)(p.seed * 2654435761u + builtScene * 40503u + 99));
        mic = clampf (p.mic, .02f, 2.f); distMul = std::pow (10.f, (clamp01 (p.distance) - .5f) * 2.f);
        busyMul = std::pow (2.f, (clamp01 (p.busy) - .5f) * 4.f);
        // weather starts in the middle
        gust = .45f; gustSlow = 0; for (auto& x : gustHist) x = .45f; histPos = 0; dir = prng.uni () < .5f ? 1.f : -1.f; travel = prng.R (1.5f, 4.f); act = .5f;
        drW = drR = drWa = drL = drH = 0; setPh = prng.uni () * kTwoPi;
        effective (0.f);
        // ---- where things are
        waterAz = prng.R (-60, 60); roadAz = prng.R (-80, 80); roadAz2 = roadAz > 0 ? roadAz - prng.R (80, 140) : roadAz + prng.R (80, 140);
        nind = 0;
        for (int i = 0; i < sc->rustles && nind < kInds; i++) { Ind& d = ind[nind++]; d = Ind (); d.mood = prng.uni () < .6f ? 1.6f : .2f; d.interval = prng.R (12, 25); d.level = 1.f; placeInd (d); }
        buildCrickets ();
        buildWind ();
        buildRainThings ();
        buildStream ();
        // ---- fixed filters
        for (int c = 0; c < 2; c++) {
            bedLp[c].set (6500, qdB (.5f), sr); humBp[c].set (700.f, .6f, sr); humLpZ[c] = 0;
            washHp[c].set (260.f, .6f, sr); washLp[c].set (7500.f, .6f, sr); rlLp[c].set (420, qdB (.5f), sr);
            surfMid[c].set (800.f, .5f, sr); hissHp[c].set (500, .7f, sr); bufLp[c].set (85, .7f, sr);
            stHp[c].set (680.f, .7f, sr); wLp[c].set (300, qdB (.5f), sr); wHp[c].set (150.f, .7f, sr);
        }
        const float hp = std::sin (roadAz * kPi / 180.f) * .5f; humPL = std::cos ((hp + 1) * kPi / 4); humPR = std::sin ((hp + 1) * kPi / 4);
        // ---- reverb with the scene's decay; short slap echoes from hard walls (city)
        fdn.setup (sr, sc->rt); fdn.out = revScale[builtScene];
        preL = (int)(prng.R (.008f, .022f) * sr); preR = (int)(prng.R (.008f, .022f) * sr);
        slapOn = sc->slap;
        for (int k = 0; k < 6; k++) {
            slapTapL[k] = std::min (kSlap - 1, (int)(prng.R (.012f, .09f) * sr)); slapTapR[k] = std::min (kSlap - 1, (int)(prng.R (.012f, .09f) * sr));
            slapGL[k] = prng.R (.3f, .8f) * (prng.uni () < .5f ? -1.f : 1.f) * .08f; slapGR[k] = prng.R (.3f, .8f) * (prng.uni () < .5f ? -1.f : 1.f) * .08f;
        }
        hpL.set (35, qdB (.7f), sr); hpR.set (35, qdB (.7f), sr);
        toneK = kTc (1.f / (kTwoPi * 1000.f));
        // flutter of leaves: about 40 flicks a second, each dying out in 15 ms; fizz of foam: faster and finer
        shotDec = std::exp (-1.f / (.015f * sr)); shotMean = 40.f * .015f; shotThresh = (uint32_t)(40.0 / sr * 4294967296.0);
        fzDec = std::exp (-1.f / (.004f * sr)); fzMean = 150.f * .004f; fzThresh = (uint32_t)(150.0 / sr * 4294967296.0);
        nPat = nObj = nTrickle = nMicro = nLeaf = nReed = 1;
        swellPh = 0; swellPeriod = 8; cdet = 0; cg = cgT = 0;
        built = true;
    }
    void placeInd (Ind& d) { d.dist = prng.expR (2, 8); d.az = prng.R (-90, 90); }

    // Crickets: close ones each get their own part of the field; a few more sing far away.
    void buildCrickets () {
        const int nNear = sc->chirpers + sc->trillers;
        ncr = std::min (kCrickets, nNear + sc->farCrickets);
        int order[kCrickets]; for (int i = 0; i < nNear; i++) order[i] = i;
        for (int i = nNear - 1; i > 0; i--) { int j = prng.RI (0, i); std::swap (order[i], order[j]); }
        for (int i = 0; i < ncr; i++) {
            Cricket& c = cr[i]; c = Cricket ();
            c.far = i >= nNear;
            c.kind = c.far ? (prng.uni () < .6f ? CR_CHIRP : CR_TRILL) : (i < sc->chirpers ? CR_CHIRP : CR_TRILL);
            if (c.kind == CR_CHIRP) {   // field cricket: 4.4-5.1 kHz, pulses 30-38 ms apart, 2.4-3.8 chirps a second
                c.hz = prng.R (4400, 5100); c.period = prng.R (.030f, .038f); c.nPulse = prng.uni () < .7f ? 4 : 3; c.chirpPeriod = prng.R (.26f, .42f);
            } else {                    // wood cricket: a soft purring trill of 60-80 pulses a second
                c.hz = prng.R (4200, 5600); c.period = prng.R (.012f, .017f);
            }
            if (c.far) { c.az = prng.R (-90, 90); c.dist = prng.expR (40, 140); }
            else { const float w = 180.f / nNear; c.az = -90.f + (order[i] + .5f) * w + prng.R (-.4f, .4f) * w; c.dist = prng.expR (2, 15); }
            c.level = .14f; c.mood = prng.uni () < .6f ? 1.6f : .2f;
            c.state = 0; c.wait = (int)((.3f + i * .37f + prng.uni () * .5f) * sr);
            setPlace (c.pl, c.az, c.dist, c.level, spE * .5f, !c.far);
        }
    }
    // Wind: five patches of vegetation across the field. A gust reaches them one after the other.
    void buildWind () {
        for (int i = 0; i < kPatches; i++) {
            WindPatch& pt = patch[i]; pt = WindPatch ();
            pt.pan = clampf (-.84f + i * .42f + prng.R (-.12f, .12f), -1.f, 1.f);
            pan2 (pt.pan, pt.gl, pt.gr, pt.dL, pt.dR);
            pt.band = prng.R (.75f, 1.3f); pt.q = prng.R (.28f, .4f);
            pt.bp.set (sc->leaf * pt.band, pt.q, sr);
        }
        setPatchDelays ();
        for (auto& pt : patch) pt.delay = pt.delayT;
        hissGain = .3f * (.3f + .7f * sc->veg);
        sparkle = .25f + .45f * sc->veg + .3f * sc->reeds;
    }
    void setPatchDelays () { for (auto& pt : patch) pt.delayT = (pt.pan * dir + 1.f) * .5f * travel; }
    // Things the rain hits and places where water drips.
    void buildRainThings () {
        nobj = 0;
        auto add = [&] (float f1lo, float f1hi, float ratioLo, float ratioHi, float qlo, float qhi, float burst, float level) {
            if (nobj >= kObj) return;
            RainObject& o = obj[nobj++]; o.pan = prng.R (-1, 1); o.f1 = prng.R (f1lo, f1hi); o.f2 = o.f1 * prng.R (ratioLo, ratioHi);
            o.q1 = prng.R (qlo, qhi); o.q2 = o.q1 * .7f; o.burst = burst; o.level = level;
        };
        auto bigLeaf = [&] () { add (350, 800, 1.7f, 2.2f, 3, 5, .0012f, 1.f); };
        auto metal   = [&] (float lo, float hi) { add (lo, hi, 2.3f, 2.9f, 28, 50, .00015f, .5f); };
        auto plastic = [&] () { add (300, 700, 1.6f, 2.f, 8, 12, .0004f, .8f); };
        auto wood    = [&] () { add (250, 500, 2.f, 2.6f, 5, 8, .0005f, .8f); };
        auto stone   = [&] () { add (1800, 3200, 1.4f, 1.7f, 5, 9, .00015f, .6f); };
        switch (sc->objects) {
        case 0: bigLeaf (); bigLeaf (); bigLeaf (); wood (); break;                                    // forest, pond, beach: only what grows
        case 1: metal (700, 1500); stone (); plastic (); bigLeaf (); bigLeaf (); wood (); break;       // garden: gutter, tiles, a chair, a bench
        case 2: wood (); metal (500, 900); plastic (); bigLeaf (); break;                              // farm: fence post, gate, trough
        default: metal (900, 1800); metal (400, 800); plastic (); add (180, 350, 2.f, 2.5f, 12, 20, .0005f, .9f); add (1200, 2500, 1.5f, 2.f, 12, 18, .00015f, .5f); stone (); break;   // city: sills, drainpipe, bin, car roof, skylight
        }
        // drippers: kind 0 into a puddle, 1 on metal, 2 on leaves or soil, 3 on wood or plastic, 4 on stone
        static const int kinds[4][kDrip] = {{2, 0, 2, 2, 0, 2}, {0, 1, 2, 0, 3, 2}, {2, 0, 3, 2, 1, 0}, {0, 1, 4, 0, 3, 1}};
        ndrip = kDrip;
        for (int i = 0; i < ndrip; i++) {
            Dripper& d = drip[i]; d = Dripper (); d.kind = kinds[std::min (3, sc->objects)][i];
            d.pan = prng.R (-1, 1); d.period = prng.expR (.3f, 2.2f); d.level = prng.R (.5f, 1.f); d.thresh = .02f + .13f * i; d.count = (int)(prng.uni () * d.period * sr);
            switch (d.kind) {
            case 0: d.f = prng.expR (700, 2400); break;                  // the bubble a drop leaves in a puddle
            case 1: d.f = prng.expR (600, 1800); d.q = prng.R (30, 50); break;
            case 2: d.f = prng.expR (450, 900); d.q = prng.R (2, 3); break;
            case 3: d.f = prng.expR (280, 600); d.q = prng.R (6, 9); break;
            default: d.f = prng.expR (2200, 4000); d.q = prng.R (3, 5); break;
            }
        }
        tricklePan = prng.R (-.9f, .9f);
        // the resonances of the farther rain follow what the scene's ground is made of
        for (int k = 0; k < kBank; k++) {
            const float u = (k + .5f) / kBank; float f, q;
            if (u < sc->sLeaf) { f = prng.R (2000, 6400); q = prng.R (1.3f, 2.5f); }
            else if (u < sc->sLeaf + sc->sSoft) { f = prng.R (3300, 9700); q = prng.R (.8f, 1.2f); }
            else if (u < sc->sLeaf + sc->sSoft + sc->sHard) { f = prng.R (5500, 13500); q = prng.R (1.5f, 3.f); }
            else { f = prng.R (4500, 10000); q = 1.f; }
            f = std::min (f, sr * .4f);
            const float w = kTwoPi * f / sr, r = std::exp (-kPi * f / (q * sr));
            bkA1[k] = 2.f * r * std::cos (w); bkA2[k] = r * r; bkIn[k] = std::sin (w);
            bkL1[k] = bkL2[k] = bkR1[k] = bkR2[k] = bkXl[k] = bkXr[k] = 0.f;
        }
    }
    // Stream: four small cascades along its course, each with its own range of bubble sizes and rhythm.
    void buildStream () {
        static const float lo[kCasc] = {800, 1000, 1500, 900}, hi[kCasc] = {6000, 9000, 12000, 8000}, at[kCasc] = {-.6f, -.2f, .15f, .55f};
        int order[kCasc] = {0, 1, 2, 3};
        for (int i = kCasc - 1; i > 0; i--) { int j = prng.RI (0, i); std::swap (order[i], order[j]); }
        for (int i = 0; i < kCasc; i++) {
            Cascade& c = casc[i]; c = Cascade ();
            c.pan = at[i] + prng.R (-.1f, .1f); c.fLo = lo[order[i]] * prng.R (.9f, 1.15f); c.fHi = hi[order[i]] * prng.R (.9f, 1.1f);
            c.rate = prng.R (110, 190); c.gHz = prng.R (2.5f, 6.5f); c.gPh = 0; c.depth = prng.R (.4f, .9f); c.level = prng.R (.7f, 1.f);
        }
        stLpZ[0] = stLpZ[1] = 0; stWalk[0] = stWalk[1] = 0; stMod[0] = stMod[1] = 1;
    }

    // Where a sound lands in the two microphones: level difference and arrival-time difference.
    void pan2 (float pan, float& gl, float& gr, int& dL, int& dR) const {
        pan = clampf (pan, -1.f, 1.f);
        const float a = (pan * .95f + 1.f) * kPi / 4.f; gl = std::cos (a); gr = std::sin (a);
        const int off = (int)std::lround (pan * mic / 343.f * sr); dL = off > 0 ? off : 0; dR = off < 0 ? -off : 0;
    }
    // The full microphone model for a fixed source (crickets).
    void setPlace (Place& pl, float az, float dist, float level, float refl, bool newRefl) {
        const float d = dist * distMul, s = std::sin (az * kPi / 180.f);
        pl.air.set (std::max (700.f, 19000.f / (1.f + d / 35.f)), qdB (.4f), sr);
        pl.g = level * 8.f / (8.f + d);
        const float itd = mic * s / 343.f;
        pl.dL = (int)std::lround (std::max (0.f, itd) * sr); pl.dR = (int)std::lround (std::max (0.f, -itd) * sr);
        const float pp = s * .95f;
        pl.gl = std::cos ((pp + 1.f) * kPi / 4.f) * 1.2f; pl.gr = std::sin ((pp + 1.f) * kPi / 4.f) * 1.2f;
        pl.send = clampf (d / 60.f, .15f, 1.2f);
        pl.rk = 1.f - std::exp (-kTwoPi * 1744.f / sr);
        if (newRefl) {
            pl.nr = 4; pl.rz = 0;
            for (int k = 1; k <= 4; k++) {
                const float rp = rng.bi (), off = (.021f * k + rng.uni () * .019f) * sr, it = rp * mic / 343.f * sr;
                pl.rL[k - 1] = (int)(off + std::max (0.f, it)); pl.rR[k - 1] = (int)(off + std::max (0.f, -it));
                const float g = rng.bi () / std::sqrt ((float)k);
                pl.rgl[k - 1] = g * std::sqrt (1.f - .84f * rp); pl.rgr[k - 1] = g * std::sqrt (1.f + .84f * rp);
            }
        }
        pl.rscale = refl;
    }
    inline void emit (Place& pl, float x) {
        float lp, bp, hp; pl.air.tick (x, lp, bp, hp);
        const float y = lp * pl.g;
        L[(pos + pl.dL) & kMask] += y * pl.gl; Rr[(pos + pl.dR) & kMask] += y * pl.gr; S[pos] += y * pl.send;
        if (pl.nr) {
            pl.rz += pl.rk * (y - pl.rz);
            const float z = pl.rz * pl.rscale;
            for (int k = 0; k < pl.nr; k++) { L[(pos + pl.rL[k]) & kMask] += z * pl.rgl[k]; Rr[(pos + pl.rR[k]) & kMask] += z * pl.rgr[k]; }
        }
    }

    // ----------------------------------------------------------------------------------------
    // grains
    // ----------------------------------------------------------------------------------------
    Grain* newGrain () {
        if (nFree == 0) return nullptr;
        const int i = freeList[--nFree]; active[nActive++] = i;
        grains[i] = Grain (); return &grains[i];
    }
    // Something is hit. f, q: the resonance of what was hit; burst: how long the impact itself lasts (s);
    // lpHz: dulling by distance or a soft surface (0 = none). The level is evened out over f, q and burst.
    void tap (float f, float q, float burst, float amp, float pan, float lpHz, float send, int wait = 0) {
        Grain* g = newGrain (); if (!g) return;
        f = clampf (f, 40.f, sr * .42f);
        const float w = kTwoPi * f / sr, r = std::exp (-kPi * f / (q * sr)), r2 = r * r;
        g->a1 = 2.f * r * std::cos (w); g->a2 = r2;
        const float gain2 = (1.f + r2) / ((1.f - r2) * (1.f + r2 * r2 - 2.f * r2 * std::cos (2.f * w)));   // noise gain of the resonator
        const float mb = std::max (1.f, burst * sr * .5f), mr = 1.f / (1.f - r2);                         // samples in the burst / in the ring
        g->exc = amp * 1.732f / std::sqrt (gain2 * std::min (1.f, mb / mr));
        g->excDec = std::exp (-1.f / (burst * sr));
        g->lpK = (lpHz > 0.f && lpHz < sr * .4f) ? 1.f - std::exp (-kTwoPi * lpHz / sr) : 1.f;
        g->len = (int)(burst * 5.f * sr + std::min (.25f * sr, 6.9f * mr * 2.f)) + 8;
        pan2 (pan, g->gl, g->gr, g->offL, g->offR); g->send = send; g->wait = wait;
    }
    // A bubble (van den Doel 2005): a sine at f = 3/radius that dies out at a rate set by the radius
    // (d = 0.13/r + 0.0072 r^-1.5) and rises in pitch (factor 1 + xi d t) as the bubble nears the surface.
    void bubble (float f, float amp, float xi, float pan, float lpHz, float send, int wait = 0) {
        Grain* g = newGrain (); if (!g) return;
        f = clampf (f, 100.f, sr * .4f);
        const float d = .0433f * f + .001386f * f * std::sqrt (f);
        const float w = kTwoPi * f / sr, r = std::exp (-d / sr);
        g->w = w; g->r = r; g->a1 = 2.f * r * std::cos (w); g->a2 = r * r;
        g->y2 = -amp * std::sin (w) / (r * r);                      // starts the ring at zero, without a click
        g->dw = w * xi * d * 16.f / sr;
        g->lpK = (lpHz > 0.f && lpHz < sr * .4f) ? 1.f - std::exp (-kTwoPi * lpHz / sr) : 1.f;
        g->len = (int)std::min (.3f * sr, 6.f / d * sr) + 4;
        pan2 (pan, g->gl, g->gr, g->offL, g->offR); g->send = send; g->wait = wait;
    }
    inline void renderGrains () {
        for (int a = 0; a < nActive;) {
            Grain& g = grains[active[a]];
            if (g.wait > 0) { g.wait--; a++; continue; }
            float x = 0.f;
            if (g.exc > 1e-7f) { x = rng.bi () * g.exc; g.exc *= g.excDec; }
            const float y = g.a1 * g.y1 - g.a2 * g.y2 + x;
            g.y2 = g.y1; g.y1 = y;
            g.lp += g.lpK * (y - g.lp);
            L[(pos + g.offL) & kMask] += g.lp * g.gl; Rr[(pos + g.offR) & kMask] += g.lp * g.gr; S[pos] += g.lp * g.send;
            if (g.dw != 0.f && (g.n & 15) == 15) { g.w += g.dw; if (g.w > 2.6f) g.dw = 0.f; g.a1 = 2.f * g.r * std::cos (g.w); }
            if (++g.n >= g.len) { freeList[nFree++] = active[a]; active[a] = active[--nActive]; } else a++;
        }
    }
    // Poisson clock: true when the next grain is due. countdown is in samples, rate per second.
    inline bool due (float& countdown, float rate) {
        if (rate <= 0.f) return false;
        if ((countdown -= 1.f) > 0.f) return false;
        countdown += std::max (1.f, -std::log (1.f - rng.uni () * .999999f) / rate * sr);
        return true;
    }

    // ---- rain
    // One raindrop. Most are far and faint, a few are close (their number falls with the cube of the
    // level, as for sources spread over the ground). What it sounds like depends on what it lands on.
    void rainDrop () {
        const float u = rng.uni ();
        const float near = std::min (5.f, 1.f / std::sqrt (std::max (.01f, rng.uni ())));       // 1 = far .. 5 = right here
        const float size = std::pow (rng.uni () * rng.uni (), 1.f - .4f * rE);                  // most drops are small; heavier rain has bigger ones
        const float pan = rng.bi ();
        const float lp = near > 2.2f ? 0.f : 9000.f + 3600.f * near;                            // far drops are duller
        const float a = dropAmp * near * (.45f + 1.1f * size);
        if (u < sc->sLeaf)                                   // a leaf: a dull pat, lower for a big drop
            tap ((2000.f + 4400.f * rng.uni ()) * (1.25f - .5f * size), 1.3f + 1.5f * rng.uni (), (.0005f + .0015f * rng.uni ()) * (.7f + size), a, pan, lp, .2f);
        else if (u < sc->sLeaf + sc->sSoft)                  // soil, sand, grass: a soft, short hiss
            tap (3300.f + 6400.f * rng.uni (), .7f + .4f * rng.uni (), .0003f + .0008f * rng.uni (), a * .8f, pan, lp > 0.f ? std::min (lp, 10000.f) : 10000.f, .2f);
        else if (u < sc->sLeaf + sc->sSoft + sc->sHard)      // stone, tiles, asphalt: a crisp tick
            tap (5500.f + 8000.f * rng.uni (), 1.5f + 2.5f * rng.uni (), .00012f + .00035f * rng.uni (), a * .9f, pan, lp, .25f);
        else {                                               // water: a small splash, and often the bubble it leaves
            tap (4000.f + 4800.f * rng.uni (), .8f, .0002f, a * .45f, pan, lp, .2f);
            if (rng.uni () < .6f) bubble (1800.f * std::pow (4.f, rng.uni ()) * (1.2f - .5f * size), a * .7f, .1f + .4f * rng.uni (), pan, lp, .2f, (int)((.003f + .012f * rng.uni ()) * sr));
        }
    }
    void objectHit () {
        if (nobj == 0) return;
        const RainObject& o = obj[rng.RI (0, nobj - 1)];
        const float a = .02f * rainG * o.level * rng.expR (.25f, 1.f);
        tap (o.f1 * rng.R (.98f, 1.02f), o.q1, o.burst, a, o.pan, 0.f, .25f);
        tap (o.f2 * rng.R (.98f, 1.02f), o.q2, o.burst, a * .5f, o.pan, 0.f, .25f);
    }
    void fireDripper (Dripper& d) {
        const float a = dripAmp * d.level * rng.R (.7f, 1.f), f = d.f * rng.R (.96f, 1.04f);
        switch (d.kind) {
        case 0:   // into a puddle: the splash, then the bubble's "plink"; now and then a second, smaller bubble
            tap (rng.R (3000, 5000), .8f, .00025f, a * .3f, d.pan, 0.f, .3f);
            bubble (f, a, .15f + .35f * rng.uni (), d.pan, 0.f, .3f, (int)(rng.R (.004f, .02f) * sr));
            if (rng.uni () < .25f) bubble (f * rng.R (1.5f, 2.2f), a * .4f, .3f, d.pan, 0.f, .3f, (int)(rng.R (.03f, .07f) * sr));
            break;
        case 1: tap (f, d.q, .00015f, a * .5f, d.pan, 0.f, .3f); tap (f * 2.6f, d.q * .7f, .00015f, a * .25f, d.pan, 0.f, .3f); break;      // metal: it rings
        case 2: tap (f, d.q, .0015f, a, d.pan, 0.f, .25f); tap (rng.R (2000, 3000), 1.2f, .0006f, a * .5f, d.pan, 0.f, .25f); break;       // leaf or soil: a pat
        case 3: tap (f, d.q, .0005f, a * .8f, d.pan, 0.f, .25f); tap (f * 2.1f, d.q * .7f, .0005f, a * .3f, d.pan, 0.f, .25f); break;      // wood or plastic: a tock
        default: tap (f, d.q, .0002f, a * .6f, d.pan, 0.f, .3f); break;                                                                    // stone: a tick
        }
    }
    // ---- stream
    // A small bubble at one of the cascades: 0.8 to 12 kHz, the higher ones quieter and shorter.
    void streamBubble (const Cascade& c) {
        const float f = c.fLo * std::pow (c.fHi / c.fLo, rng.uni ()), d = rng.uni ();
        const float a = .13f * waterG * streamGain * c.level * std::pow (1000.f / f, .3f) * (.15f + .85f * d * d);
        bubble (f, a, .05f + .1f * rng.uni (), streamCentre + (c.pan + .07f * rng.tri ()) * streamSpread, streamLp, streamSend);
    }
    // Now and then a bigger bubble: a low "glug".
    void glug () {
        const Cascade& c = casc[rng.RI (0, kCasc - 1)];
        const float f = 350.f * std::pow (2.6f, rng.uni ());
        bubble (f, .05f * waterG * streamGain * rng.R (.4f, 1.f), .1f + .2f * rng.uni (), streamCentre + c.pan * streamSpread, streamLp, streamSend);
    }
    // ---- wind in leaves and reeds
    void leafTick () {
        const WindPatch& pt = patch[rng.RI (0, kPatches - 1)];
        const float a = pt.v / 1.2f; if (rng.uni () > a * a) return;          // the patch that is in the gust rustles most
        const float amp = .006f * windPow * std::min (4.f, 1.f / std::sqrt (std::max (.03f, rng.uni ())));
        tap (sc->leaf * rng.R (.45f, 1.5f), rng.R (.9f, 2.f), rng.R (.00025f, .001f), amp, pt.pan + rng.R (-.18f, .18f), 7000.f, .15f);
    }
    void reedClack () {
        const WindPatch& pt = patch[rng.RI (0, kPatches - 1)];
        const float a = pt.v / 1.2f; if (rng.uni () > a * a) return;
        const float amp = .006f * windPow * std::min (4.f, 1.f / std::sqrt (std::max (.03f, rng.uni ())));
        tap (rng.R (900, 2600), rng.R (3, 7), .00015f, amp, pt.pan + rng.R (-.18f, .18f), 6000.f, .15f);   // hollow stalks knocking
    }

    // ----------------------------------------------------------------------------------------
    // weather and behaviour, every 0.2 s
    // ----------------------------------------------------------------------------------------
    void effective (float dt) {
        // slow drift: mean-reverting random walks with a time constant of 45 s
        if (dt > 0) {
            auto walk = [&] (float& x) { x = clampf (x - x * dt / 45.f + rng.gauss () * std::sqrt (dt) * .09f, -1.f, 1.f); };
            walk (drW); walk (drR); walk (drWa); walk (drL); walk (drH);
        }
        const float dr = clamp01 (p.drift);
        wE = clamp01 (sceneRel (p.wind, sc->wind) * (1.f + dr * .9f * drW));
        rE = clamp01 (sceneRel (p.rain, sc->rain) * (1.f + dr * .9f * drR));
        waE = clamp01 (sceneRel (p.water, sc->water) * (1.f + dr * .4f * drWa));
        lifeE = clamp01 (sceneRel (p.life, sc->life) * (1.f + dr * .6f * drL));
        humE = clamp01 (sceneRel (p.human, sc->human) * (1.f + dr * .6f * drH));
        spE = sceneRel (p.space, sc->space);
    }
    void tick () {
        const float dt = .2f;
        effective (dt);
        // follow the knobs that move sources: distance, microphone spacing, reverb
        const float dm = std::pow (10.f, (clamp01 (p.distance) - .5f) * 2.f), mc = clampf (p.mic, .02f, 2.f);
        const bool moved = std::fabs (dm - distMul) > 1e-4f || std::fabs (mc - mic) > 1e-4f;
        distMul = dm; mic = mc;
        for (int i = 0; i < ncr; i++) if (moved || std::fabs (cr[i].pl.rscale - spE * .5f) > 1e-3f) setPlace (cr[i].pl, cr[i].az, cr[i].dist, cr[i].level, spE * .5f, false);
        if (moved) for (auto& pt : patch) pan2 (pt.pan, pt.gl, pt.gr, pt.dL, pt.dR);
        const float w = wE, r = rE, wa = waE, h = humE;
        busyMul = std::pow (2.f, (clamp01 (p.busy) - .5f) * 4.f);   // 0.25 .. 1 .. 4 times as often
        // ---- wind: gusts are a random walk around a mean that itself wanders slowly; a gust crosses the field in a few seconds
        gustSlow = clampf (gustSlow - gustSlow * dt / 30.f + rng.gauss () * std::sqrt (dt) * .03f, -.25f, .25f);
        gust = clampf (gust + (.45f + gustSlow - gust) * dt * .25f + rng.gauss () * std::sqrt (dt) * .17f, 0.f, 1.f);
        gustHist[histPos] = gust; histPos = (histPos + 1) & (kHist - 1);
        if (rng.uni () < dt / 40.f) { dir = -dir; setPatchDelays (); }
        act = clampf (act + (.5f - act) * dt * .05f + rng.gauss () * std::sqrt (dt) * .06f, 0.f, 1.f);
        windPow = w > .003f ? std::pow (w, 1.1f) * 1.6f : 0.f;
        rLeaf = sc->veg * 420.f * w * v3mean; rReed = sc->reeds * 260.f * w * v3mean;
        // ---- air, town hum, recorder, reverb
        bedT = .02f * sc->bed * (1.f + h * .8f);
        humT = h * sc->hum * .03f * (.7f + .6f * act);
        humLpK = 1.f - std::exp (-kTwoPi * clampf (2500.f / std::sqrt (distMul), 500.f, 5000.f) / sr);   // from far away only the dull part arrives
        hissT = p.hiss * .010f;
        revT = spE * 1.6f;
        xfT = 343.f / (2.f * mic);
        // ---- rain: the far wash, the low roar of heavy rain, and how many single drops are heard
        rainGT = std::min (1.f, r * 1.8f);
        rPat = r > .01f ? (40.f + 1400.f * std::pow (r, 1.4f)) : 0.f;
        // every doubling of distance holds four times as many drops, each half as loud: the same energy again.
        // The nearest are single grains; the next two doublings ring the resonances; the rest is a dull wash.
        rwT = .02f * rainGT * std::sqrt (rPat / 570.f) * 8.f * (.85f + .3f * gust); rlT = r * r * .04f;
        rObj = r > .01f ? 16.f * std::min (1.f, 2.f * r) * busyMul : 0.f;
        dripLevel = (sc->water_type == W_DRIPS ? wa : 0.f) + .8f * r;
        dripSpeed = (.6f + 1.6f * std::min (1.f, dripLevel)) * std::sqrt (busyMul);
        rTrickle = sc->objects ? 60.f * clamp01 (dripLevel - .45f) : 0.f;
        dripAmp = .05f + .06f * (sc->water_type == W_DRIPS ? wa : 0.f);                 // with the Water knob up, the dripping comes forward
        if (r > .5f && rng.uni () < dt / 80.f * (sc->thunder ? 1.f : .5f) * busyMul) startThunder (1.f);
        // ---- water
        waterGT = std::pow (wa, .8f);
        if (sc->water_type == W_SURF) {
            surfT = wa * .1f; streamT = 0; rMicro = 0; for (auto& c : casc) c.rateNow = 0;
            if (wa > .02f && now >= waveNext) waveNext = now + std::max (2.f, startWave (wa) * rng.R (.55f, .85f) / std::sqrt (busyMul));
        } else if (sc->water_type == W_STREAM) {
            surfT = 0; streamT = std::pow (wa, .8f) * .5f * streamGain; rMicro = wa > .01f ? 4.f * (.35f + .65f * wa) : 0.f;
            // a stream 12 m away (times the Distance knob): level, dulling, reverb and how wide it sounds
            const float d = 12.f * distMul;
            streamGain = 20.f / (8.f + d); streamLp = std::max (700.f, 19000.f / (1.f + d / 35.f)); streamSend = clampf (d / 60.f, .15f, 1.2f) * .3f;
            streamSpread = clampf (.45f / std::sqrt (distMul), .1f, .95f); streamCentre = std::sin (waterAz * kPi / 180.f) * .8f;
            const float wp = streamCentre * .9f; streamPL = std::cos ((wp + 1) * kPi / 4); streamPR = std::sin ((wp + 1) * kPi / 4);
            stLpK = 1.f - std::exp (-kTwoPi * std::min (4000.f, streamLp) / sr);
        } else { surfT = 0; streamT = 0; rMicro = 0; for (auto& c : casc) c.rateNow = 0; }
        // ---- wildlife: singing and moving are less likely in rain and gusts, and when the mood is low
        lifeNow = lifeE * (1.f - .7f * r) * (1.f - .5f * w * gust) * (.5f + act);
        for (int i = 0; i < ncr; i++) {
            Cricket& c = cr[i];
            const float on = clamp01 (lifeE * 1.5f * (1.f - r) * (1.f - w * .6f));
            c.gT = on * (c.mood > 1 ? 1.f : .25f);
            if (rng.uni () < dt / 30.f) c.mood = c.mood > 1 ? .2f : 1.6f;
        }
        for (int i = 0; i < nind; i++) {
            Ind& d = ind[i];
            if (rng.uni () < dt / 25.f) d.mood = d.mood > 1 ? .2f : 1.6f;
            if (now < d.busy) continue;
            const float rate = lifeNow * d.mood * (now < d.boost ? 2.5f : 1.f) / d.interval * busyMul;
            if (rng.uni () < rate * dt) {
                const float len = startRustle (d.az, d.dist, d.level);
                d.busy = now + len + .8;
                for (int k = 0; k < nind; k++) if (k != i) ind[k].boost = now + 5;   // one animal moving sets off another
                placeInd (d);                                                         // next time it is somewhere else
            }
        }
        // ---- people: cars on the road, aircraft
        if (sc->car > 0 && rng.uni () < dt * h * sc->car / 13.f * busyMul) startCar (1.f);
        if (sc->hum > 0 && rng.uni () < dt * h * sc->hum / 3.f * std::sqrt (busyMul)) startCar (.5f + act, true);   // the traffic far off: one vehicle after the other
        if (sc->plane > 0 && rng.uni () < dt * h * sc->plane / 150.f * busyMul) startPlane (1.f);
    }
    // The gust at a patch: the value from 'delay' seconds ago, read smoothly between the 0.2 s steps.
    inline float gustAt (float delay) const {
        const float idx = (delay + .2f * (float)tickCount / tickS) * 5.f;
        const int i0 = (int)idx; const float fr = idx - i0;
        const float a = gustHist[(histPos - 1 - i0) & (kHist - 1)], b = gustHist[(histPos - 2 - i0) & (kHist - 1)];
        return a + (b - a) * fr;
    }

    // ----------------------------------------------------------------------------------------
    // control rate: every 32 samples. Smooths levels and retunes what follows the weather.
    // ----------------------------------------------------------------------------------------
    void control () {
        const float dtc = kCtl / sr;
        rainG += (rainGT - rainG) * kc500; waterG += (waterGT - waterG) * kc500;
        dropAmp = .02f * rainG; bankAmp = dropAmp * .72f;
        rwG += (rwT - rwG) * kc500; rlG += (rlT - rlG) * kc500; streamG += (streamT - streamG) * kc500; surfG += (surfT - surfG) * kc500;
        bedG += (bedT - bedG) * kc500; humG += (humT - humG) * kc1s; hissG += (hissT - hissG) * kc300; revG += (revT - revG) * kc300;
        xf += (xfT - xf) * kc300;
        bedXl.set (xf, qdB (.7f), sr); bedXh[0].set (xf, qdB (.7f), sr); bedXh[1].set (xf, qdB (.7f), sr);
        // ---- wind: each patch hears the gust at its own moment, with its own turbulence on top
        if (windPow > 0.f) {
            float sumL = 0, sumR = 0, wl = 0, wr = 0, v3 = 0;
            // turbulence at two scales on top of the gust: quick flutter and swirls of a second or two
            const float ou = dtc / .4f, os = std::sqrt (2.f * ou) * .18f, ou2 = dtc / 1.6f, os2 = std::sqrt (2.f * ou2) * .2f;
            for (auto& pt : patch) {
                pt.delay += (pt.delayT - pt.delay) * (dtc / 4.f);                // when the wind turns, the order in which the gusts arrive changes gradually
                const float gd = gustAt (pt.delay);
                pt.turb += -pt.turb * ou + rng.tri () * os; pt.turb2 += -pt.turb2 * ou2 + rng.tri () * os2;
                const float v = clampf (gd + (pt.turb + pt.turb2) * (.3f + .7f * gd), 0.f, 1.3f);
                pt.v = v; v3 += v * v * v;
                const float sp = .45f + .75f * v;                                // loudness follows the wind speed steeply (speed to the power 2.5)
                pt.amp += (windPow * sp * sp * std::sqrt (sp) * .93f - pt.amp) * kc300;
                pt.bp.set (sc->leaf * pt.band * (.62f + .55f * v), pt.q, sr);   // and the hiss gets brighter
                sumL += v * pt.gl * pt.gl; wl += pt.gl * pt.gl; sumR += v * pt.gr * pt.gr; wr += pt.gr * pt.gr;
            }
            v3mean = v3 / kPatches;
            chanV[0] = sumL / wl; chanV[1] = sumR / wr;
            for (int c = 0; c < 2; c++) {
                const float sp = .6f + .5f * chanV[c];                           // the low rush comes from all around, so it swells less
                wBody[c] += (windPow * sp * std::sqrt (sp) * .25f * (1.2f - .35f * sc->veg) - wBody[c]) * kc500;
                wF[c] += (700.f + 700.f * wE * chanV[c] - wF[c]) * kc500;
                wLp[c].set (wF[c], qdB (.5f), sr);
                // wind on the capsules: only in strong gusts, and different for each microphone
                bufFl[c] += -bufFl[c] * (dtc / .08f) + rng.tri () * std::sqrt (2.f * dtc / .08f) * .5f;
                const float x = std::max (0.f, wE * chanV[c] * (1.f + .5f * bufFl[c]) - .45f);
                bufG[c] += (x * x * 12.f * p.hiss - bufG[c]) * kc50;
            }
        } else { for (auto& pt : patch) pt.amp *= .98f; wBody[0] *= .98f; wBody[1] *= .98f; bufG[0] *= .9f; bufG[1] *= .9f; v3mean = 0; }
        // ---- slow wander of the beds, so nothing stands still: rain comes in sheets, far traffic comes and goes
        for (int c = 0; c < 2; c++) {
            washWalk[c] += -washWalk[c] * (dtc / 1.5f) + rng.tri () * std::sqrt (2.f * dtc / 1.5f) * .18f; washMod[c] = std::max (.4f, 1.f + washWalk[c]);
            humWalk[c] += -humWalk[c] * (dtc / 6.f) + rng.tri () * std::sqrt (2.f * dtc / 6.f) * .15f; humMod[c] = std::max (.5f, 1.f + humWalk[c]);
        }
        bedWalk += -bedWalk * (dtc / 12.f) + rng.tri () * std::sqrt (2.f * dtc / 12.f) * .2f;

        // rain comes in sheets: the number of drops wavers over a few seconds
        rainWalk += -rainWalk * (dtc / 4.f) + rng.tri () * std::sqrt (2.f * dtc / 4.f) * .28f;
        rainFl = clampf (1.f + rainWalk, .45f, 1.9f);
        bankThresh = (uint32_t)(std::min (.9f, rPat * rainFl * 15.f / sr) * 4294967296.0);
        // ---- stream: every cascade gurgles in its own rhythm
        if (rMicro > 0.f) for (auto& c : casc) {
            // the water surges irregularly: quick swells of a tenth of a second on slower ones of a few seconds
            const float tq = .5f / c.gHz;
            c.gPh += -c.gPh * (dtc / tq) + rng.tri () * std::sqrt (2.f * dtc / tq);
            c.slow += -c.slow * (dtc / 2.f) + rng.tri () * std::sqrt (2.f * dtc / 2.f) * .4f;
            c.gur = clampf (1.f + c.depth * c.gPh + c.slow, .08f, 2.6f);
            c.rateNow = c.rate * (.35f + .65f * waE) * c.gur;
        }
        for (int c = 0; c < 2; c++) {   // the rush itself is steady: it only wavers a little, slowly
            stWalk[c] += -stWalk[c] * (dtc / 3.f) + rng.tri () * std::sqrt (2.f * dtc / 3.f) * .1f; stMod[c] = std::max (.5f, 1.f + stWalk[c]);
        }
        // ---- surf: the roar breathes with the swell, a little later on the right
        if (surfG > 1e-6f) {
            swellPh += kTwoPi * dtc / swellPeriod; if (swellPh >= kTwoPi) { swellPh -= kTwoPi; swellPeriod = rng.R (5.2f, 10.6f); }
            const float a = .5f + .5f * std::sin (swellPh), b = .5f + .5f * std::sin (swellPh - .37f);
            swellL = .4f + .12f + .84f * a * a; swellR = .4f + .12f + .84f * b * b;
        }
        setPh += kTwoPi * dtc / 55.f; if (setPh > kTwoPi) setPh -= kTwoPi;
        // ---- crickets fade in and out with the weather
        for (int i = 0; i < ncr; i++) cr[i].g += (cr[i].gT - cr[i].g) * kc2s;
        // ---- master: gain, tone and width from the knobs; the compressor's gain from the level it measured
        const float gn = clamp01 (p.gain) / .55f; volG = gn * gn * .95f;
        toneOn = std::fabs (p.tone - .5f) > 1e-3f;
        if (toneOn) { toneHi = std::pow (10.f, 4.5f * (clamp01 (p.tone) - .5f) * 2.f / 20.f); toneLo = 1.f / toneHi; }
        sideG = clamp01 (p.width);
        // compressor: threshold -16 dB, ratio 6, soft knee of 8 dB, make-up gain 2.51
        const float xdb = 20.f * std::log10 (cdet + 1e-9f);
        float ydb;
        if (xdb < -20.f) ydb = xdb; else if (xdb > -12.f) ydb = -16.f + (xdb + 16.f) / 6.f;
        else { const float z = xdb + 20.f; ydb = xdb + (1.f / 6.f - 1.f) * z * z / 16.f; }
        cgT = std::pow (10.f, (ydb - xdb) / 20.f) * 2.51f * volG;
    }

    // ----------------------------------------------------------------------------------------
    // events
    // ----------------------------------------------------------------------------------------
    // Thunder. Close by: a few sharp, bright claps, then rolling for a quarter of a minute. Far away:
    // only a long, dull roll. Every clap and peal is its own burst of noise from its own direction; the
    // later ones come from farther along the lightning channel, so they arrive duller and softer. As in
    // recordings of real thunder, most of the sound sits between 100 and 700 Hz, not in the deep bass.
    void startThunder (float vel) {
        Thunder* th = nullptr; for (auto& t : thunder) if (!t.on) { th = &t; break; }
        if (!th) return;
        *th = Thunder ();
        const float u = rng.uni (); const int cls = u < .25f ? 0 : (u < .7f ? 1 : 2);    // near, in between, far
        static const float A[3] = {1.f, .6f, .3f}, top[3] = {2600, 1100, 450}, late[3] = {420, 330, 240};
        th->total = cls == 0 ? rng.R (14, 20) : (cls == 1 ? rng.R (14, 22) : rng.R (12, 20));
        th->np = cls == 0 ? rng.RI (16, 20) : (cls == 1 ? rng.RI (12, 18) : rng.RI (8, 12));
        const int cracks = cls == 0 ? rng.RI (3, 5) : (cls == 1 ? rng.RI (2, 3) : 0);
        const float level = .38f * vel, span = th->total * .45f;
        for (int i = 0; i < th->np; i++) {
            Peal& pl = th->p[i]; pl = Peal ();
            float start, atk, tau, fc, amp;
            if (i < cracks) {   // the claps at the start: sudden and bright when close
                start = i == 0 ? 0.f : (cls == 0 ? rng.R (.04f, .9f) : rng.R (.15f, 1.4f));
                atk = (cls == 0 ? rng.R (.015f, .04f) : rng.R (.04f, .1f)); tau = (cls == 0 ? rng.R (.3f, .8f) : rng.R (.5f, 1.f));
                fc = top[cls] * rng.R (.6f, 1.5f); amp = A[cls] * rng.R (.6f, 1.f);
            } else {            // the rolling: peal after peal, each duller, softer and longer
                const float x = std::pow (rng.uni (), 1.4f); start = (cls == 2 ? 0.f : .15f) + span * x;
                atk = (cls == 2 ? rng.R (.15f, .5f) : rng.R (.04f, .2f)); tau = rng.R (.5f, 1.3f) * (1.f + 1.5f * x);
                fc = top[cls] * .55f * std::pow (late[cls] / (top[cls] * .55f), x) * rng.R (.75f, 1.3f); amp = A[cls] * rng.R (.3f, .7f) * (1.f - .65f * x);
            }
            pl.start = (int)(start * sr); pl.atk = std::max (1, (int)(atk * sr)); pl.dec = std::exp (-1.f / (tau * sr)); pl.life = pl.atk + (int)(6.f * tau * sr);
            pl.amp = amp * level; pl.f.set (fc, sr);
            const float pp = rng.R (-.9f, .9f), a = (pp + 1.f) * kPi / 4.f; pl.gl = std::cos (a); pl.gr = std::sin (a);
            pl.send = .4f + .6f * i / th->np;
        }
        // the long tail that all the echoes merge into
        th->rum.set (260.f, sr); th->rumA = level * A[cls] * .35f;
        th->len = (int)(th->total * sr); th->on = true;
        VW_LOG (3, 0.f, cls == 0 ? 800.f : (cls == 1 ? 3000.f : 9000.f));
        eventsFired++;
    }
    inline void renderThunder (Thunder& th) {
        float l = 0, r = 0, s = 0;
        for (int i = 0; i < th.np; i++) {
            Peal& pl = th.p[i];
            const int age = th.t - pl.start;
            if (age < 0 || age > pl.life) continue;
            if (age < pl.atk) pl.env = pl.amp * (float)age / pl.atk; else pl.env *= pl.dec;
            const float y = pl.f.tick (rng.bi () * 1.732f) * pl.f.norm * pl.env;
            l += y * pl.gl; r += y * pl.gr; s += y * pl.send;
        }
        // the tail: it swells in, waxes and wanes, and dies away slowly
        if (--th.amN <= 0) { th.amT = rng.R (.35f, 1.f); th.amN = (int)(rng.R (.3f, .9f) * sr); }
        th.am += (th.amT - th.am) * (4.f / sr);
        const float tt = th.t / sr, hold = th.total * .15f, env = std::min (1.f, tt / .5f) * (tt < hold ? 1.f : std::exp (-(tt - hold) / (th.total * .17f)));
        const float y = th.rum.tick (rng.bi () * 1.732f) * th.rum.norm * th.rumA * env * th.am;
        l += y; r += y; s += y * .6f;
        if ((th.t & 31) == 0) {   // thunder is rough: its level flutters quickly as the sound of each stretch of the flash arrives
            const float k = 32.f / (.15f * sr); th.rough += -th.rough * k + rng.tri () * std::sqrt (2.f * k); th.rg = std::exp (.45f * th.rough);
        }
        l *= th.rg; r *= th.rg; s *= th.rg;
        L[pos] += l; Rr[pos] += r; S[pos] += s;
        if (++th.t >= th.len) th.on = false;
    }

    // A vehicle on the road: mostly cars, now and then a van or lorry, or a scooter. Measured on real
    // pass-bys, what is heard is the road noise of the tyres (a hump around 1 kHz, more with speed, with
    // a few narrow tones that the tread sings), one low tone of the engine with weak overtones, shifted
    // by Doppler, and on a wet road, spray. The level flutters a little: no road is smooth.
    // far = true: one of the stream of vehicles on a road far off, which together make the hum of a town.
    void startCar (float vel, bool far = false) {
        int nFar = 0, nNear = 0; for (auto& v : pass) if (v.on) (v.far ? nFar : nNear)++;
        if (far ? nFar >= 3 : nNear >= 4) return;
        Pass* c = nullptr; for (auto& v : pass) if (!v.on) { c = &v; break; }
        if (!c) return;
        *c = Pass (); c->far = far;
        const float u = rng.uni ();
        c->kind = u < .78f ? 0 : (u < .9f ? 1 : 2);
        c->d0 = rng.expR (std::max (5.f, sc->carD0), std::max (10.f, sc->carD1)) * distMul;
        c->v = rng.R (sc->carV0, sc->carV1) * (c->kind == 1 ? .85f : (c->kind == 2 ? .8f : 1.f));
        c->dir = rng.uni () < .5f ? 1.f : -1.f;
        c->road = (sc->slap && rng.uni () < .4f) ? roadAz2 : roadAz;                     // the city has a second street
        float side = clampf (9.f * c->d0 / c->v, 5.f, sc->slap ? 11.f : 24.f);           // seconds it is heard before and after it passes
        if (far) { c->d0 = rng.expR (120.f, 350.f) * std::sqrt (distMul); c->v = rng.R (14.f, 28.f); side = rng.R (7.f, 12.f); c->road = roadAz; }
        c->len = (int)(2.f * side * sr); c->t0 = side;
        const float sp = c->v / 14.f;
        c->lvl = clampf (9.f / c->d0, .012f, .35f) * sp * std::sqrt (sp) * 1.3f * vel;
        if (far) c->lvl = .06f * rng.R (.5f, 1.f) * vel / std::sqrt (distMul);
        c->tyreHz = 950.f * std::pow (sp, .4f); c->tyreLvl = 1.f; c->rumble = .2f;
        c->fFire = rng.R (57, 97); c->engAmp = rng.R (.25f, .5f);
        if (c->kind == 1) { c->tyreHz = 700; c->rumble = .5f; c->fFire = rng.R (36, 58); c->engAmp = rng.R (.9f, 1.3f); c->lvl *= 1.4f; }
        if (c->kind == 2) { c->tyreLvl = .35f; c->rumble = .1f; c->fFire = rng.R (75, 130); c->engAmp = rng.R (1.6f, 2.4f); c->lvl *= .7f; }
        c->rk = 1.f - std::exp (-kTwoPi * 180.f / sr);
        c->h2 = rng.R (.35f, 1.f); c->h3 = rng.R (.08f, .35f);
        // the tread of the tyres sings: a few narrow tones inside the road noise, different for every car
        c->treadHz[0] = rng.R (350, 800); c->treadHz[1] = c->treadHz[0] * rng.R (1.3f, 2.2f); c->treadHz[2] = c->treadHz[1] * rng.R (1.2f, 1.8f);
        for (int k = 0; k < 3; k++) c->treadLvl[k] = rng.R (.3f, 1.f) * 3.f;
        c->wetBp.set (4500, .6f, sr); c->wet = rE > .25f ? rE : 0.f;
        c->on = true;
        if (far) return;                        // the far stream is not counted or shown as events
        VW_LOG (4, 0.f, c->d0);
        eventsFired++;
    }
    inline void renderPass (Pass& c) {
        if ((c.t & 15) == 0) {
            const float ts = c.t / sr - c.t0, x = c.v * ts, r = std::sqrt (c.d0 * c.d0 + x * x);
            const float u = (float)c.t / c.len, win = std::min (1.f, std::min (u, 1.f - u) * 6.f);
            c.g = c.lvl * std::pow (c.d0 / r, 1.3f) * win;
            const float dop = 1.f / (1.f + c.v * x / r / 343.f);                          // Doppler: higher while it approaches
            float az = c.road + c.dir * std::atan2 (x, c.d0) * 180.f / kPi;               // where it is; behind the microphones folds to the front
            while (az > 90.f) az = 180.f - az;
            while (az < -90.f) az = -180.f - az;
            pan2 (std::sin (az * kPi / 180.f), c.gl, c.gr, c.dL, c.dR);
            c.air.set (clampf (40000.f / (1.f + r / 6.f), 500.f, 14000.f), .6f, sr);      // air and ground take the highs of a far car
            c.tyre.set (c.tyreHz * dop, 1.f, sr);
            for (int k = 0; k < 3; k++) c.tread[k].set (c.treadHz[k] * dop, 8.f, sr);
            { const float a = kTwoPi * c.fFire * dop / sr; c.cw = std::cos (a); c.sw = std::sin (a); }
            c.lump += -c.lump * .05f + rng.tri () * .3f;                    // the engine never runs perfectly evenly
            { const float k = 16.f / (.008f * sr); c.rough += -c.rough * k + rng.tri () * std::sqrt (2.f * k); c.rg = std::exp (.35f * c.rough); }   // nor is the road smooth
            c.gW = c.wet > 0.f ? c.g * c.g / c.lvl * c.wet * .5f : 0.f;
            c.send = clampf (r / 120.f, .15f, 1.f) * .35f;
        }
        const float n = c.pk.tick (rng.bi ());
        c.rz += c.rk * (n - c.rz);
        float y = (c.tyre.bpn (n) * c.tyreLvl + c.rz * c.rumble) * c.rg;
        { const float nc = c.ec * c.cw - c.es * c.sw; c.es = c.ec * c.sw + c.es * c.cw; c.ec = nc; }
        // sine, second overtone (sin 2a = 2 sin a cos a) and third (sin 3a = sin a (4 cos^2 a - 1))
        y += (c.es + c.h2 * 2.f * c.es * c.ec + c.h3 * c.es * (4.f * c.ec * c.ec - 1.f)) * (1.f + .12f * c.lump) * c.engAmp * .2f;
        for (int k = 0; k < 3; k++) y += c.tread[k].bpn (n) * c.treadLvl[k] * c.tyreLvl;
        y = c.air.lp (y) * c.g;
        if (c.gW > 0.f) y += c.wetBp.bpn (rng.white ()) * c.gW;
        L[(pos + c.dL) & kMask] += y * c.gl; Rr[(pos + c.dR) & kMask] += y * c.gr; S[pos] += y * c.send;
        if (++c.t >= c.len) c.on = false;
    }

    // An aircraft: a jet (a far roar) or a propeller plane (a drone whose pitch falls as it passes).
    // The sound also reaches the microphones by way of the ground, a little later; the two paths
    // interfere, and as the plane passes the delay changes, which gives the slowly sweeping colour.
    void startPlane (float vel) {
        Plane* a = nullptr; for (auto& v : plane) if (!v.on) { a = &v; break; }
        if (!a) return;
        a->on = false; a->t = 0; a->cpos = 0; a->sc1 = a->sc2 = a->sc3 = 0; a->flutPh = 0; a->ec = 1; a->es = 0;
        a->pkS = Pink (); a->pkL = Pink (); a->pkR = Pink (); a->roar = LP2 (); a->lpL = SVF (); a->lpR = SVF ();
        memset (a->combL, 0, sizeof (a->combL)); memset (a->combR, 0, sizeof (a->combR));
        a->kind = rng.uni () < .3f ? 1 : 0;
        const float dq = std::sqrt (distMul);
        if (a->kind == 0) {   // a jet, high up: a broad roar with the drone of its engines in it
            a->H = rng.R (2500, 9000) * dq; a->v = rng.R (130, 230); a->y0 = rng.R (0, 3000); a->len = (int)(rng.R (45, 70) * sr); a->lvl = rng.R (.035f, .07f);
            a->f0 = rng.R (60, 110); a->h[0] = 1.f; a->h[1] = rng.R (.2f, .6f); a->h[2] = rng.R (.1f, .4f); a->h[3] = rng.R (0.f, .2f);
        } else {              // a small propeller plane, low: the blades give a strong tone with many overtones
            a->H = rng.R (300, 900) * dq; a->v = rng.R (45, 65); a->y0 = rng.R (0, 600); a->len = (int)(rng.R (35, 55) * sr); a->lvl = rng.R (.14f, .26f);
            a->f0 = rng.R (70, 110); a->h[0] = rng.R (.6f, 1.f); a->h[1] = rng.R (.5f, 1.f); a->h[2] = rng.R (.3f, .8f); a->h[3] = rng.R (.2f, .6f);
        }
        a->lvl *= 1.15f * vel / dq;
        a->dir = rng.uni () < .5f ? 1.f : -1.f; a->az0 = rng.R (-.3f, .3f);
        a->roar.set (180, sr);
        a->on = true;
        VW_LOG (5, 0.f, a->H);
        eventsFired++;
    }
    inline void renderPlane (Plane& a) {
        if ((a.t & 15) == 0) {
            const float dt = 16.f / sr, ts = (a.t - a.len / 2) / sr, x = a.v * ts, hr = std::sqrt (a.H * a.H + a.y0 * a.y0), r = std::sqrt (hr * hr + x * x);
            const float u = (float)a.t / a.len, win = .5f - .5f * std::cos (kTwoPi * u);
            // turbulence between the plane and the ground makes the level and the brightness waver
            a.sc1 += -a.sc1 * (dt / .5f) + rng.tri () * std::sqrt (2.f * dt / .5f) * .2f;
            a.sc2 += -a.sc2 * (dt / 1.2f) + rng.tri () * std::sqrt (2.f * dt / 1.2f) * .3f;
            a.g = a.lvl * (hr / r) * win * std::max (.3f, 1.f + a.sc1);
            a.dly = clampf (2.f * 1.5f * (a.H / r) / 343.f * sr, 2.f, kPlaneComb - 3.f);   // extra path over the ground, microphones 1.5 m up
            const float pp = clampf (a.az0 + a.dir * std::atan2 (x, hr) * (2.f / kPi) * .9f, -1.f, 1.f), an = (pp + 1.f) * kPi / 4.f;
            a.gl = std::cos (an) * 1.2f; a.gr = std::sin (an) * 1.2f;
            const float fc = (a.kind == 0 ? clampf (3.2e6f / r, 250.f, 6000.f) : clampf (2.5e6f / r, 600.f, 7000.f)) * std::max (.4f, 1.f + .25f * a.sc2) * (a.kind == 0 ? 2.f : 1.f);
            a.lpL.set (fc, .6f, sr); a.lpR.set (fc, .6f, sr);
            // the tone: shifted by Doppler, wavering as the air between is never still
            { const float an2 = kTwoPi * a.f0 / (1.f + a.v * x / r / 343.f) / sr; a.cw = std::cos (an2); a.sw = std::sin (an2); }
            a.sc3 += -a.sc3 * (dt / .25f) + rng.tri () * std::sqrt (2.f * dt / .25f) * .3f;
            a.flutPh += kTwoPi * 5.3f * dt; a.flut = std::max (.2f, 1.f + a.sc3 + (a.kind == 1 ? .1f * std::sin (a.flutPh) : 0.f));
            a.toneG = (a.kind == 0 ? .3f : .1f) * a.flut;
        }
        const float sh = a.pkS.tick (rng.bi ());
        float xl, xr;
        if (a.kind == 0) { const float ro = a.roar.tick (sh) * .9f; xl = sh * .7f + a.pkL.tick (rng.bi ()) * .5f + ro; xr = sh * .7f + a.pkR.tick (rng.bi ()) * .5f + ro; }
        else { xl = (sh * .5f + a.pkL.tick (rng.bi ()) * .3f) * .5f; xr = (sh * .5f + a.pkR.tick (rng.bi ()) * .3f) * .5f; }
        {   // sin a, sin 2a, sin 3a, sin 4a from one rotating pair
            const float nc = a.ec * a.cw - a.es * a.sw; a.es = a.ec * a.sw + a.es * a.cw; a.ec = nc;
            const float c2 = a.ec * a.ec, tone = a.es * (a.h[0] + a.h[1] * 2.f * a.ec + a.h[2] * (4.f * c2 - 1.f) + a.h[3] * 4.f * a.ec * (2.f * c2 - 1.f)) * a.toneG;
            xl += tone; xr += tone;
        }
        const int i0 = (int)a.dly; const float fr = a.dly - i0; const int m = kPlaneComb - 1;
        a.combL[a.cpos] = xl; a.combR[a.cpos] = xr;
        xl += .6f * (a.combL[(a.cpos - i0) & m] * (1.f - fr) + a.combL[(a.cpos - i0 - 1) & m] * fr);
        xr += .6f * (a.combR[(a.cpos - i0) & m] * (1.f - fr) + a.combR[(a.cpos - i0 - 1) & m] * fr);
        a.cpos = (a.cpos + 1) & m;
        const float yl = a.lpL.lp (xl) * a.g * a.gl, yr = a.lpR.lp (xr) * a.g * a.gr;
        L[pos] += yl; Rr[pos] += yr; S[pos] += (yl + yr) * .08f;
        if (++a.t >= a.len) a.on = false;
    }

    // A wave on the shingle beach, as three stretches that break one after the other along the shore.
    // Each rises, breaks (a low thump and a roar), runs up as fizzing foam and drags the pebbles back.
    // Returns its length in seconds.
    float startWave (float wa) {
        const float set = .75f + .5f * (.5f + .5f * std::sin (setPh));                   // waves come in sets: every so often bigger ones
        const float A = wa * rng.R (.25f, .5f) * set * .55f * 22.f / (8.f + 14.f * distMul);
        const float P = rng.R (1.3f, 2.4f), dur = rng.R (5, 8), from = rng.R (-.95f, .95f), to = clampf (from + rng.R (-1.2f, 1.2f), -1.f, 1.f), stagger = rng.R (.25f, .8f);
        for (int k = 0; k < 3; k++) {
            WaveSeg* w = nullptr; for (auto& v : wave) if (!v.on) { w = &v; break; }
            if (!w) break;
            *w = WaveSeg ();
            w->A = A * rng.R (.75f, 1.1f) * .75f; w->P = P * rng.R (.92f, 1.08f); w->dur = dur; w->tcD = rng.R (.7f, 1.5f); w->tcF = rng.R (.9f, 1.6f);
            w->pan0 = from + (to - from) * k * .5f; w->pan1 = clampf (w->pan0 + (to - from) * .2f, -1.f, 1.f);
            w->boom = k == 0 ? 1.f : .35f; w->lpMul = clampf (1.f / std::sqrt (distMul), .35f, 1.5f);
            w->wait = (int)(k * stagger * sr) + (int)(.1f * sr); w->len = (int)((w->P + 6.5f) * sr);
            w->back.set (3500, .5f, sr); w->foam.set (4500.f, .6f, sr); w->thump.set (110.f, sr);
            w->on = true;
        }
        VW_LOG (6, from * 80.f, 14.f * distMul);
        eventsFired++;
        return dur;
    }
    inline void renderWave (WaveSeg& w) {
        if (w.wait > 0) { w.wait--; return; }
        if ((w.t & 15) == 0) {
            const float tt = w.t / sr, P = w.P, A = w.A;
            if (tt < P - .35f) w.g = A * .02f * std::pow (10.f, tt / (P - .35f));         // the swell rises ...
            else if (tt < P) w.g = A * .2f * std::pow (5.f, (tt - (P - .35f)) / .35f);   // ... steepens ...
            else if (tt < P + .25f) w.g = A;                                             // ... and breaks
            else w.g = A * std::exp (-(tt - P - .25f) / w.tcD);
            // the roar gets brighter as the wave steepens and breaks, then settles
            const float fc = tt < P ? 300.f * std::pow (1600.f / 300.f, tt / P) : std::max (750.f, 1600.f * std::pow (750.f / 1600.f, (tt - P) / 2.5f));
            w.rush.set (fc * w.lpMul, .5f, sr);
            const float tb = tt - (P - .1f);                                             // the thump of the wave falling over
            w.gBoom = tb > 0.f ? w.boom * A * .25f * std::min (1.f, tb / .015f) * std::exp (-tb / .3f) : 0.f;
            w.gF = tt > P ? A * .5f * std::min (1.f, (tt - P) / .25f) * std::exp (-(tt - P) / w.tcF) : 0.f;   // foam
            const float tw = tt - P - .9f;                                               // the backwash over the shingle
            const float bw = tw <= 0.f ? 0.f : (tw < 1.1f ? tw / 1.1f : std::exp (-(tw - 1.1f) / 1.1f));
            w.gB = A * .35f * bw;
            w.pebP = 420.f * bw * std::sqrt (bw) / sr;                                   // chance of a pebble click per sample
            w.pan = w.pan0 + (w.pan1 - w.pan0) * std::min (1.f, tt / w.dur);
            pan2 (w.pan, w.gl, w.gr, w.dL, w.dR);
        }
        float y = w.rush.bpn (w.pk.tick (rng.bi ())) * w.g * 3.f;
        if (w.gBoom > 1e-5f) y += w.thump.tick (rng.bi () * 1.732f) * w.thump.norm * w.gBoom;
        if (w.gF > 1e-5f) {
            if (rng.next () < fzThresh) w.shot += 1.f;
            w.shot *= fzDec;
            y += w.foam.bpn (rng.white ()) * w.gF * (.55f + .45f * w.shot / fzMean);     // foam fizzes: its level flickers
        }
        if (w.gB > 1e-5f) {
            y += w.back.bpn (rng.white ()) * w.gB;
            if (rng.uni () < w.pebP)                                                     // a pebble knocks against another
                tap (rng.R (1800, 6500), rng.R (2.5f, 7), rng.R (.00008f, .00025f), w.A * .1f * std::min (4.f, 1.f / std::sqrt (std::max (.04f, rng.uni ()))), w.pan + rng.R (-.2f, .2f), 0.f, .1f);
        }
        L[(pos + w.dL) & kMask] += y * w.gl; Rr[(pos + w.dR) & kMask] += y * w.gr; S[pos] += y * .05f;
        if (++w.t >= w.len) w.on = false;
    }

    // Rustling: an animal in the leaf litter. Either a scurry (many short moves) or a few hops or
    // tosses (longer moves with pauses). Every move is a swish of leaves pushed aside, with single
    // leaves crackling in it; dry litter is bright and crisp, damp litter dull. Returns the length in seconds.
    float startRustle (float az, float dist, float level) {
        RustleJob* j = nullptr; for (auto& v : rustle) if (!v.on) { j = &v; break; }
        if (!j) return 0.f;
        *j = RustleJob ();
        const float d = dist * distMul;
        j->pan = std::sin (az * kPi / 180.f); j->dpan = rng.R (-.06f, .06f);
        j->level = level * .02f * 8.f / (8.f + d) * 2.f;
        j->lpHz = std::max (700.f, 19000.f / (1.f + d / 35.f)); if (j->lpHz > 15000.f) j->lpHz = 0.f;
        j->send = clampf (d / 60.f, .15f, 1.2f) * .5f;
        j->fLo = 1200.f + 1500.f * sc->dry; j->fHi = 3500.f + 4500.f * sc->dry;
        j->bp.set (1800.f + 1500.f * sc->dry, .45f, sr); j->lpK = j->lpHz > 0.f ? 1.f - std::exp (-kTwoPi * j->lpHz / sr) : 1.f;
        j->kind = rng.uni () < .6f ? 0 : 1;
        j->movesLeft = j->kind == 0 ? rng.RI (4, 9) : rng.RI (2, 5);
        j->gap = 1; j->on = true;
        VW_LOG (2, az, dist);
        eventsFired++;
        return j->kind == 0 ? j->movesLeft * .2f : j->movesLeft * .6f;
    }
    inline void renderRustle (RustleJob& j) {
        if (!j.inMove) {
            if (--j.gap > 0) return;
            j.inMove = true; j.t = 0;
            j.moveLen = (int)((j.kind == 0 ? rng.R (.06f, .16f) : rng.R (.15f, .4f)) * sr); j.peak = rng.R (160, 420);
            pan2 (j.pan, j.gl, j.gr, j.dL, j.dR);
            if (rng.uni () < .3f) tap (rng.R (140, 300), 1.5f, .004f, j.level * .8f, j.pan, j.lpHz, j.send);   // a landing
            return;
        }
        // one move: a swish of leaves pushed aside (its level flutters), with single leaves crackling in it
        const float u = (float)j.t / j.moveLen, env = std::min (1.f, u * 10.f) * (1.f - u);
        if (--j.flN <= 0) { j.flT = rng.R (.25f, 1.6f); j.flN = (int)(rng.R (.02f, .07f) * sr); }
        j.fl += (j.flT - j.fl) * (1.f / (.012f * sr));
        j.lpZ += j.lpK * (j.bp.bpn (j.pk.tick (rng.bi ())) - j.lpZ);
        const float y = j.lpZ * j.level * env * j.fl * 6.f;
        L[(pos + j.dL) & kMask] += y * j.gl; Rr[(pos + j.dR) & kMask] += y * j.gr; S[pos] += y * j.send;
        if (rng.uni () < j.peak * env * 1.6f / sr) {
            const float x = rng.uni ();
            tap (j.fLo * std::pow (j.fHi / j.fLo, rng.uni ()), .8f + 1.7f * rng.uni (), .00015f + .0012f * x * x,
                 j.level * .5f * std::min (3.f, 1.f / std::sqrt (std::max (.1f, rng.uni ()))), j.pan + rng.R (-.05f, .05f), j.lpHz, j.send);
        }
        if (++j.t >= j.moveLen) {
            j.inMove = false; j.pan = clampf (j.pan + j.dpan, -1.f, 1.f);
            if (--j.movesLeft <= 0) j.on = false;
            else j.gap = (int)((j.kind == 0 ? rng.R (.04f, .16f) : rng.R (.15f, .6f)) * sr);
        }
    }

    // Handling noise: low thumps on the recorder itself (only from pad 43).
    void startHandling (float gain) {
        Handling& hd = handling; hd = Handling ();
        const float d = rng.R (.15f, .5f); hd.len = (int)(d * sr); hd.nb = rng.RI (1, 3); hd.gain = gain;
        for (int b = 0; b < hd.nb; b++) hd.at[b] = rng.R (0, d * .6f);
        hd.k = 1.f - std::exp (-kTwoPi * 92.f / sr); hd.on = true;
        VW_LOG (7, 0.f, 0.f);
        eventsFired++;
    }
    inline void renderHandling (Handling& hd) {
        const float tt = hd.t / sr; float e = 0;
        for (int b = 0; b < hd.nb; b++) { const float xx = tt - hd.at[b]; if (xx > 0) e += std::exp (-xx / .05f) * std::min (1.f, xx * 400.f); }
        hd.z += hd.k * (rng.bi () - hd.z);
        dirIn += (hd.z * e * 9.f + rng.bi () * .02f * e * std::exp (-tt / .01f)) * hd.gain;
        if (++hd.t >= hd.len) hd.on = false;
    }
    void pad (int which, float vel) {
        switch (which) {
        case 0: startThunder (vel); break;
        case 1: startCar (vel); break;
        case 2: startPlane (vel); break;
        case 3: { Dripper d; d.kind = 0; d.pan = rng.R (-.9f, .9f); d.f = rng.expR (700, 2400); d.level = (.8f + 1.2f * vel) * .11f / std::max (.02f, dripAmp); fireDripper (d); VW_LOG (8, d.pan * 80.f, 3.f); eventsFired++; } break;
        case 4: gust = clampf (.7f + .3f * vel, 0.f, 1.f); for (int i = 0; i < 6; i++) gustHist[(histPos - 1 - i) & (kHist - 1)] = gust; VW_LOG (9, 0.f, 0.f); eventsFired++; break;   // the wind jumps, then settles by itself
        case 5: startWave (std::max (.4f, waE) * (.5f + .5f * vel)); break;
        case 6: startRustle (rng.R (-90, 90), rng.R (2, 5), .5f + vel); break;
        case 7: startHandling (.3f + .6f * vel); break;
        }
    }

    // ----------------------------------------------------------------------------------------
    // crickets
    // ----------------------------------------------------------------------------------------
    void cricketPulse (Cricket& c) {
        c.plen = std::max (16, (int)(c.period * (c.kind == CR_CHIRP ? rng.R (.52f, .6f) : rng.R (.55f, .68f)) * sr));
        c.pi = 0;
        if (c.kind == CR_CHIRP) { static const float ramp[4] = {.4f, .72f, .93f, 1.f}; c.pamp = ramp[std::min (3, c.pulseIdx)] * rng.R (.9f, 1.f); }   // each pulse of a chirp is louder
        else c.pamp = std::min (1.f, (c.pulseIdx + 1) / 6.f) * rng.R (.85f, 1.f);                                                                      // a trill swells in
        const float ph = rng.uni () * kTwoPi; c.oc = std::cos (ph); c.os = std::sin (ph);
        // the pulse swells quickly (the first 30 %) and dies away more slowly, as a real wing stroke does
        const float ea = (kPi * .5f) / (.3f * c.plen); c.ecw = std::cos (ea); c.esw = std::sin (ea); c.ec = 1.f; c.es = 0.f; c.rising = true;
        c.state = 2; c.sounding = true;
    }
    void cricketChirp (Cricket& c) {
        c.pulseIdx = 0; c.chz = c.hz * rng.R (.997f, 1.003f);
        c.pulsesLeft = c.kind == CR_CHIRP ? (rng.uni () < .1f ? c.nPulse - 1 : c.nPulse) : (int)(rng.R (1.2f, 7.f) / c.period);
        cricketPulse (c);
    }
    inline void renderCricket (Cricket& c) {
        switch (c.state) {
        case 0:   // a pause between bouts of song
            if (--c.wait > 0) return;
            if (c.g < 1e-3f) { c.wait = (int)(.5f * sr); return; }                       // too wet or windy: look again later
            c.chirpsLeft = c.kind == CR_CHIRP ? rng.RI (15, 90) : rng.RI (2, 8);
            cricketChirp (c); return;
        case 1: if (--c.wait <= 0) cricketPulse (c); return;                             // between two pulses
        case 3: if (--c.wait <= 0) { if (c.g < 1e-3f) { c.state = 0; c.wait = 1; } else cricketChirp (c); } return;   // between two chirps
        default: break;
        }
        // in a pulse: a pure tone whose pitch falls by about 3 %, under a smooth envelope
        if ((c.pi & 15) == 0) { const float a = kTwoPi * c.chz * (1.012f - .03f * c.pi / c.plen) / sr; c.cw = std::cos (a); c.sw = std::sin (a); }
        const float nc = c.oc * c.cw - c.os * c.sw; c.os = c.oc * c.sw + c.os * c.cw; c.oc = nc;
        const float ne = c.ec * c.ecw - c.es * c.esw; c.es = c.ec * c.esw + c.es * c.ecw; c.ec = ne;
        if (c.rising && c.ec <= 0.f) { c.rising = false; const float ed = (kPi * .5f) / (.7f * c.plen); c.ecw = std::cos (ed); c.esw = std::sin (ed); }
        emit (c.pl, (c.os + .1f * c.os * c.oc + .02f * rng.bi ()) * c.es * c.es * c.pamp * c.g);
        if (++c.pi < c.plen) return;
        c.pulseIdx++; c.sounding = false;
        if (--c.pulsesLeft > 0) { c.state = 1; c.wait = std::max (1, (int)(c.period * sr) - c.plen); return; }
        if (--c.chirpsLeft > 0) {   // the next chirp: crickets keep a steady beat, and skip one now and then
            const float gap = c.kind == CR_CHIRP ? std::max (.05f, c.chirpPeriod - c.nPulse * c.period) * rng.R (.94f, 1.06f) + (rng.uni () < .04f ? c.chirpPeriod : 0.f) : rng.R (.3f, 2.5f);
            c.state = 3; c.wait = (int)(gap * sr); return;
        }
        c.state = 0; c.wait = (int)((c.kind == CR_CHIRP ? rng.R (1.5f, 9.f) : rng.R (2.f, 12.f)) / ((.3f + 1.4f * lifeE) * busyMul) * sr);
    }

    // ----------------------------------------------------------------------------------------
    // one sample
    // ----------------------------------------------------------------------------------------
    void renderSample (float& outL, float& outR) {
        now += 1.0 / sr;
        // ---- what starts now: single drops, bubbles, drips, leaves
        if (due (nPat, rPat * rainFl)) rainDrop ();
        if (due (nObj, rObj)) objectHit ();
        if (dripLevel > .02f) for (int i = 0; i < ndrip; i++) {
            Dripper& d = drip[i];
            if (dripLevel > d.thresh && --d.count <= 0) { fireDripper (d); d.count = (int)(d.period / dripSpeed * rng.R (.88f, 1.12f) * sr); }
        }
        if (due (nTrickle, rTrickle)) bubble (900.f * std::pow (5.f, rng.uni ()), dripAmp * .15f * rng.R (.3f, 1.f), .2f, tricklePan + .05f * rng.tri (), 0.f, .25f);   // water running from a gutter
        if (rMicro > 0.f) {
            for (auto& c : casc) if (due (c.count, c.rateNow)) streamBubble (c);
            if (due (nMicro, rMicro)) glug ();
        }
        if (due (nLeaf, rLeaf)) leafTick ();
        if (due (nReed, rReed)) reedClack ();
        // ---- everything that is written into the rings
        for (auto& j : rustle) if (j.on) renderRustle (j);
        renderGrains ();
        for (int i = 0; i < ncr; i++) renderCricket (cr[i]);
        for (auto& v : thunder) if (v.on) renderThunder (v);
        for (auto& v : pass) if (v.on) renderPass (v);
        for (auto& v : plane) if (v.on) renderPlane (v);
        for (auto& v : wave) if (v.on) renderWave (v);
        if (handling.on) renderHandling (handling);
        if (windPow > 0.f || patch[0].amp > 1e-6f) {   // wind in the vegetation: five patches, each hissing and fluttering at its own level
            for (auto& pt : patch) {
                if (rng.next () < shotThresh) pt.shot += 1.f;
                pt.shot *= shotDec;
                const float y = pt.bp.bpn (pt.pk.tick (rng.bi ())) * pt.amp * hissGain * (1.f + sparkle * (pt.shot - shotMean));
                L[(pos + pt.dL) & kMask] += y * pt.gl; Rr[(pos + pt.dR) & kMask] += y * pt.gr;
            }
        }
        // ---- read the rings at the current position
        float l = L[pos], r = Rr[pos]; const float send = S[pos];
        L[pos] = Rr[pos] = S[pos] = 0.f; pos = (pos + 1) & kMask;
        // ---- beds
        if (bedG > 1e-6f) {   // air tone: lows shared by both microphones, highs independent (a spaced pair)
            const float sh = bedXl.lp (pkBedS.tick (rng.bi ())), g = bedG * (1.f + bedWalk);
            l += bedLp[0].lp (sh + bedXh[0].hp (pkBed[0].tick (rng.bi ()))) * g;
            r += bedLp[1].lp (sh + bedXh[1].hp (pkBed[1].tick (rng.bi ()))) * g;
        }
        if (humG > 1e-6f) {   // far traffic: the steady part, where single vehicles can no longer be told apart
            humLpZ[0] += humLpK * (humBp[0].bpn (pkHum2[0].tick (rng.bi ())) - humLpZ[0]);
            humLpZ[1] += humLpK * (humBp[1].bpn (pkHum2[1].tick (rng.bi ())) - humLpZ[1]);
            l += humLpZ[0] * humG * humMod[0] * humPL * 4.f; r += humLpZ[1] * humG * humMod[1] * humPR * 4.f;
        }
        if (wBody[0] + wBody[1] > 1e-6f) {   // the low rush of the wind itself
            const float shared = pkWindS.tick (rng.bi ()) * .7f;
            l += wHp[0].hp (wLp[0].lp (shared + pkWind[0].tick (rng.bi ()) * .7f)) * wBody[0];
            r += wHp[1].hp (wLp[1].lp (shared + pkWind[1].tick (rng.bi ()) * .7f)) * wBody[1];
        }
        if (rwG > 1e-6f) {    // rain farther off, where single drops merge: it comes in sheets, differently left and right
            l += washLp[0].lp (washHp[0].hp (pkWash[0].tick (rng.bi ()))) * rwG * washMod[0] * rainFl;
            r += washLp[1].lp (washHp[1].hp (pkWash[1].tick (rng.bi ()))) * rwG * washMod[1] * rainFl;
        }
        if (rlG > 1e-6f) { l += rlLp[0].lp (pkRain[0].tick (rng.bi ())) * rlG; r += rlLp[1].lp (pkRain[1].tick (rng.bi ())) * rlG; }
        if (bankThresh) {     // rain a little farther off: drops at random moments set the resonances ringing
            if (rng.next () < bankThresh) {
                const uint32_t h = rng.next (); const int k = (int)(((h & 0xFFFFu) * (uint32_t)kBank) >> 16);
                const float pn = (float)(h >> 16) * (1.f / 65536.f);
                const float a = bankAmp * bkIn[k] / std::sqrt (1.f + 15.f * rng.uni ());   // from as loud as the farthest single drop to a quarter of that
                bkXl[k] += a * (1.f - pn) * 1.3f; bkXr[k] += a * pn * 1.3f;
            }
            float bl = 0.f, br = 0.f;
            for (int k = 0; k < kBank; k++) {
                const float yl = bkA1[k] * bkL1[k] - bkA2[k] * bkL2[k] + bkXl[k]; bkL2[k] = bkL1[k]; bkL1[k] = yl; bl += yl; bkXl[k] = 0.f;
                const float yr = bkA1[k] * bkR1[k] - bkA2[k] * bkR2[k] + bkXr[k]; bkR2[k] = bkR1[k]; bkR1[k] = yr; br += yr; bkXr[k] = 0.f;
            }
            l += bl; r += br;
        }
        if (streamG > 1e-6f) {   // the body of the stream
            stLpZ[0] += stLpK * (stHp[0].hp (pkStream[0].tick (rng.bi ())) - stLpZ[0]);
            stLpZ[1] += stLpK * (stHp[1].hp (pkStream[1].tick (rng.bi ())) - stLpZ[1]);
            const float yl = stLpZ[0] * streamG * stMod[0] * streamPL, yr = stLpZ[1] * streamG * stMod[1] * streamPR;
            l += yl; r += yr; S[pos] += (yl + yr) * .5f * streamSend;
        }
        if (surfG > 1e-6f) {     // surf farther along the coast
            const float nl = pkSurf[0].tick (rng.bi ()), nr = pkSurf[1].tick (rng.bi ());
            l += surfMid[0].bpn (nl) * surfG * swellL * 3.f; r += surfMid[1].bpn (nr) * surfG * swellR * 3.f;
        }
        // ---- reverb: short slaps from hard walls, then the diffuse space, with a little pre-delay
        float wl, wr, sl = 0, srr = 0;
        slapHist[slapPos] = send;
        if (slapOn) {
            for (int k = 0; k < 6; k++) { sl += slapHist[(slapPos - slapTapL[k]) & (kSlap - 1)] * slapGL[k]; srr += slapHist[(slapPos - slapTapR[k]) & (kSlap - 1)] * slapGR[k]; }
        }
        slapPos = (slapPos + 1) & (kSlap - 1);
        fdn.tick (send, wl, wr);
        preBufL[prePos] = wl; preBufR[prePos] = wr;
        wl = preBufL[(prePos - preL) & (kPre - 1)]; wr = preBufR[(prePos - preR) & (kPre - 1)];
        prePos = (prePos + 1) & (kPre - 1);
        l += (wl + sl) * revG; r += (wr + srr) * revG;
        // ---- the recorder: session fade, then its own noise goes straight in
        const float sg = sessG * runG;
        l *= sg; r *= sg;
        if (hissG > 1e-6f) { l += hissHp[0].hp (rng.white ()) * hissG * sg; r += hissHp[1].hp (rng.white ()) * hissG * sg; }
        if (bufG[0] + bufG[1] > 1e-6f) { l += bufLp[0].lp (pkBuf[0].tick (rng.bi ())) * bufG[0] * sg; r += bufLp[1].lp (pkBuf[1].tick (rng.bi ())) * bufG[1] * sg; }
        l += dirIn * sg; r += dirIn * sg; dirIn = 0;
        // ---- 35 Hz rumble filter, compressor, tone tilt around 1 kHz, width (mid/side), soft clip
        l = hpL.hp (l); r = hpR.hp (r);
        const float pk = std::max (std::fabs (l), std::fabs (r));
        cdet += (pk - cdet) * (pk > cdet ? kDetA : kDetR);
        cg += (cgT - cg) * kCg;
        l *= cg; r *= cg;
        if (toneOn) {
            toneL += toneK * (l - toneL); toneR += toneK * (r - toneR);
            l = toneL * toneLo + (l - toneL) * toneHi; r = toneR * toneLo + (r - toneR) * toneHi;
        }
        const float mid = (l + r) * .5f, side = (l - r) * sideG;
        outL = softClip (mid + side); outR = softClip (mid - side);
    }
};

} // namespace veldwerk
