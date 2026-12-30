// KROES - the voice: five sources (OSC 1, OSC 2, NOISE 1, NOISE 2, CLICK) into the RESONATOR, the FILTER, the DRIVE
// (before or after the filter), the EQ and the AMP; a LOOP from the EQ back into the resonator's output; moved by the
// PITCH sweep, MOD 1 and 2, LFO 1 and 2, the PATTERN and the matrix. The kernels are generalised from the ten
// engines' code (Betonhart, Rumble Rack, GDT-1, Dark Tech, noisescaper, xerrox/unit, Noise Plethora, Open Kick,
// Antilope, the hand percussion), so each original's numbers carry over into a patch.
//
// The voice renders in control blocks of CTRL frames: parameters, modulation and coefficients are refreshed per
// block; audio, envelopes, the pitch sweep and the pattern run per frame. The resonator is mono (it is the body);
// the rest of the chain runs in one or two channels, two when a source is panned or spread.
#pragma once
#include "kr_np.h"
#include "kr_print.h"

namespace kr {

constexpr int CTRL = 16;

// what the engine shares with its voices for a block
struct Shared {
  double sr = 48000, bpm = 120;
  double wheel = 0, after = 0, bend = 0;   // bend -1..1
  int64_t clock = 0;                       // frames since the engine started (free-running LFOs)
};
// where a voice's output goes: the dry mix and the rack's three inputs (each stereo, n frames)
struct Buses { float* dry[2]; float* echo[2]; float* space[2]; float* spring[2]; float* chr[2]; float* bus[2]; const float* duck; };

// ---------------------------------------------------------------- envelopes
// the AMP and MOD envelopes: delay, attack (linear, exponential from -80 dB, analog "attack completes", quadratic),
// hold, decay (exponential, bent toward linear by the curve, times a break: a fast drop to the break level), sustain,
// release. Decay, break and release times are T60s.
struct Env {
  enum { IDLE, DELAY, ATTACK, HOLD, DECAY, SUSTAIN, RELEASE };
  int stage = IDLE; double t = 0, lvl = 0, a0 = 0, rel0 = 0, dE = 1, bE = 1, rE = 1;
  double dly = 0, st = 0, att = 0, hold = 0, dtau = 1, dcur = 0, brk = 1, sus = 1; int acur = 0;
  double kD = 1, kB = 1, kR = 1, cA = 0;
  void params(const float* v, int base, double sr) {   // base: the DELAY parameter of this envelope
    dly = v[base]; st = v[base + 1]; att = v[base + 2]; acur = (int)v[base + 3]; hold = v[base + 4];
    const double dec = v[base + 5]; dcur = v[base + 6]; brk = v[base + 7]; const double bt = v[base + 8]; sus = v[base + 9]; const double rel = v[base + 10];
    dtau = dec / T60K; kD = t60coef(dec, sr); kB = t60coef(bt, sr); kR = t60coef(rel, sr);
    cA = att > 0 ? 1 - std::exp(-1.6094379124341003 / (att * sr)) : 1;
  }
  void trigger(bool fromCurrent) {
    a0 = fromCurrent ? lvl : st; if (!fromCurrent) lvl = st;
    t = 0; stage = dly > 0 ? DELAY : ATTACK;
  }
  void release() { if (stage != IDLE && stage != RELEASE) { rel0 = lvl; rE = 1; t = 0; stage = RELEASE; } }
  void kill(double sr) { rel0 = lvl; rE = 1; t = 0; stage = RELEASE; kR = t60coef(0.012, sr); }
  bool idle() const { return stage == IDLE; }
  double tick(double dt) {
    switch (stage) {
      case IDLE: return 0;
      case DELAY: lvl = st; t += dt; if (t >= dly) { t = 0; stage = ATTACK; } return lvl;
      case ATTACK: {
        if (att <= 0) { lvl = 1; t = 0; stage = HOLD; return lvl; }
        t += dt; const double x = std::min(1.0, t / att);
        switch (acur) {
          case AC_EXP: { const double s = std::max(a0, 1e-4); lvl = s * std::pow(1 / s, x); break; }
          case AC_ANALOG: lvl += (1.25 - lvl) * cA; if (lvl >= 1) { lvl = 1; t = att; } break;
          case AC_QUAD: lvl = a0 + (1 - a0) * x * x; break;
          default: lvl = a0 + (1 - a0) * x;
        }
        if (t >= att || lvl >= 1) { lvl = 1; t = 0; stage = HOLD; }
        return lvl;
      }
      case HOLD: lvl = 1; t += dt; if (t >= hold) { t = 0; dE = 1; bE = 1; stage = DECAY; } return lvl;
      case DECAY: {
        t += dt;
        double D = dE; dE *= kD;
        if (dcur > 0) D = (1 - dcur) * D + dcur * std::max(0.0, 1 - t / (3 * dtau));
        const double B = brk + (1 - brk) * bE; bE *= kB;
        const double s = D * B;
        lvl = sus + (1 - sus) * s;
        if (s < 1e-5) { if (sus > 0) { lvl = sus; stage = SUSTAIN; } else { lvl = 0; stage = IDLE; } }
        return lvl;
      }
      case SUSTAIN: lvl = sus; return lvl;
      case RELEASE: lvl = rel0 * rE; rE *= kR; if (lvl < 1e-6) { lvl = 0; stage = IDLE; } return lvl;
    }
    return 0;
  }
};
// a source's own envelope: the AMP's segments without the release (it follows the note's time, not the gate)
struct SrcEnv {
  Env e; bool flat = true;
  void params(const float* v, int base, double sr) {   // base: the source's DELAY parameter (delay, attack, curve, hold, decay, curve, break, break time, sustain)
    float tmp[11] = {v[base], 0, v[base + 1], v[base + 2], v[base + 3], v[base + 4], v[base + 5], v[base + 6], v[base + 7], v[base + 8], 1};
    e.params(tmp, 0, sr);
    flat = v[base] <= 0 && v[base + 1] <= 0 && v[base + 8] >= 1;
  }
  void trigger() { if (flat) { e.lvl = 1; e.stage = Env::SUSTAIN; e.sus = 1; } else e.trigger(false); }
  double tick(double dt) { return flat ? 1 : e.tick(dt); }
  int stage() const { return e.stage; }
  bool silent() const { return !flat && e.stage == Env::IDLE; }
};

// ---------------------------------------------------------------- the pitch sweep (the Open Kick's, widened)
struct Sweep {
  double depth = 0, time = 0.05, hold = 0, knee = 0, expo = 1, drift = 0, driftT = 0.2, bounce = 0, bTau = 0.05; int curve = 0, dir = 0;
  void params(const float* v, double vel) {
    depth = v[kp::PITCH_DEPTH] * (1 - (1 - vel) * v[kp::PITCH_VEL]);
    time = std::max(0.001, (double)v[kp::PITCH_TIME]); hold = v[kp::PITCH_HOLD]; knee = v[kp::PITCH_KNEE] * 0.75;
    expo = std::exp2((v[kp::PITCH_SHAPE] - 0.5) * 4); curve = (int)v[kp::PITCH_CURVE]; dir = (int)v[kp::PITCH_DIR];
    drift = v[kp::PITCH_DRIFT]; driftT = std::max(0.03, (double)v[kp::PITCH_DRIFTT]); bounce = v[kp::PITCH_BOUNCE];
    bTau = clampv(time * 1.5, 0.03, 0.09);
  }
  bool active(double t) const { return std::fabs(depth) > 0.01 && (t < hold + time * (curve == PC_EXP ? 12 : 1) || dir == 1) ; }
  // the offset in semitones at time t
  double at(double t) const {
    double out = 0;
    if (std::fabs(depth) > 0.01) {
      const double x = (t - hold) / time;
      double f;   // 1 at the start of the sweep, 0 at its end
      if (curve == PC_EXP) f = x <= 0 ? 1 : std::exp(-x);
      else {
        double u;
        if (knee < 0.001 || x <= 1 - knee) u = clampv(x, 0.0, 1.0);
        else if (x >= 1 + knee) u = 1;
        else u = x + (x - (1 - knee)) * (x - (1 - knee)) / (-4 * knee);
        if (curve == PC_LINHZ) {
          const double r0 = std::exp2(depth / 12);
          return (dir == 0 ? 12 * std::log2(r0 + (1 - r0) * u) : 12 * std::log2(1 + (r0 - 1) * u)) + tail(t);
        }
        f = 1 - std::pow(u, expo);
      }
      out = dir == 0 ? depth * f : depth * (1 - f);
    }
    return out + tail(t);
  }
  double tail(double t) const {
    double o = 0;
    if (std::fabs(drift) > 0.01) o -= drift * (1 - std::exp(-t / driftT));
    if (bounce > 0.001) o += bounce * 3 * std::exp(-t / bTau) * std::sin(t * TAU * 16);
    return o;
  }
};

// ---------------------------------------------------------------- LFOs (control rate)
struct Lfo {
  double ph = 0, shv = 0, walk = 0, hx = 0.1, hy = 0.1, ch0 = 0, ch1 = 0, fadeT = 0; Rng rng{1};
  void start(uint32_t seed, double phase, bool retrig, int64_t clock, double rate, double sr) {
    rng = Rng(seed);
    ph = retrig ? phase : std::fmod(phase + clock / sr * rate, 1.0);
    shv = rng.b(); walk = 0; hx = 0.1 + rng.u() * 0.1; hy = 0.1; ch0 = ch1 = 0; fadeT = 0;
  }
  static double syncRate(int sync, double bpm) {   // Hz of a tempo division
    static const double BEATS[9] = {0, 16, 8, 4, 2, 1, 0.5, 0.25, 0.125};
    return sync > 0 && sync < 9 ? bpm / 60 / BEATS[sync] : 0;
  }
  // advance by dt seconds and return -1..1
  double tick(int shape, double rate, double fade, double dt) {
    const double prev = ph; ph += rate * dt; const bool wrap = ph >= 1; ph -= std::floor(ph);
    double y = 0;
    switch (shape) {
      case L_SINE: y = std::sin(TAU * ph); break;
      case L_TRI: y = 1 - 4 * std::fabs(std::fmod(ph + 0.25, 1.0) - 0.5); break;
      case L_SQUARE: y = ph < 0.5 ? 1 : -1; break;
      case L_SAW: y = 1 - 2 * ph; break;
      case L_RAMP: y = 2 * ph - 1; break;
      case L_SH: if (wrap || prev == 0) shv = rng.b(); y = shv; break;
      case L_SMOOTH: {   // the Noise Plethora drift: a leaky, bounded random walk
        const double st = std::sqrt(std::max(0.0, rate) * dt) * 0.78;
        walk = clampv(walk * std::pow(0.999, dt * 375) + rng.b() * st, -1.0, 1.0); y = walk; break;
      }
      case L_CHAOS: {   // the Henon map, stepped once a cycle, interpolated
        if (wrap) { const double nx = 1 - 1.4 * hx * hx + hy; hy = 0.3 * hx; hx = clampv(nx, -1.5, 1.5); ch0 = ch1; ch1 = hx / 1.3; }
        y = ch0 + (ch1 - ch0) * ph; break;
      }
    }
    if (fade > 0) { fadeT += dt; y *= std::min(1.0, fadeT / fade); }
    return y;
  }
};

// ---------------------------------------------------------------- the step pattern (per frame)
struct Pattern {
  int step = 0; double tIn = 0, len = 0.1, gate = 1, pan = 0, pitch = 0; bool ended = false, strike = false; Rng rng{5};
  void start(const Patch& P, const float* v, double stepLen, uint32_t seed) {
    rng = Rng(seed); step = 0; tIn = 0; ended = false; strike = true;
    len = stepLen * jit(v);
    gate = v[kp::PAT_GATE] > 0.5f ? P.patGate[0] : 1; pitch = v[kp::PAT_PITCHON] > 0.5f ? P.patPitch[0] : 0; pan = v[kp::PAT_PANON] > 0.5f ? P.patPan[0] : 0;
  }
  double jit(const float* v) { const int J = (int)v[kp::PAT_JITTER]; return J > 0 ? 1 + std::floor(rng.u() * (J + 1)) : 1; }
  // one frame; returns the gate multiplier
  double tick(const Patch& P, const float* v, double stepLen, double cS, double dt) {
    strike = false;
    const int n = std::max(1, (int)v[kp::PAT_STEPS]);
    tIn += dt;
    if (!ended && tIn >= len) {
      tIn -= len; step++;
      if (step >= n) { if (v[kp::PAT_LOOP] > 0.5f) step = 0; else { ended = true; step = n - 1; } }
      len = stepLen * jit(v);
      if (!ended) strike = true;
    }
    const bool gl = v[kp::PAT_GATE] > 0.5f;
    double target = gl ? P.patGate[(size_t)step] : 1;
    if (ended && gl) target = 0;
    if (gl && tIn >= v[kp::PAT_DUTY] * len) target = 0;
    gate += (target - gate) * cS;
    if (v[kp::PAT_PITCHON] > 0.5f) pitch = P.patPitch[(size_t)step];
    if (v[kp::PAT_PANON] > 0.5f) pan += (P.patPan[(size_t)step] - pan) * cS;
    if (strike && gl && P.patGate[(size_t)step] <= 0) strike = false;
    return gate;
  }
};

// ---------------------------------------------------------------- the voice
struct Voice {
  // ---- identity
  bool active = false, gate = false, killing = false;
  int key = 60, note = 60, choke = 0, duck = 0, slot = 0;
  double vel = 0.8, rnd = 0.5, keyPitch = 60, pitch = 60, pitchTarget = 60, pan0 = 0;
  uint64_t age = 0; double t = 0, gateT = 0, silentT = 0;
  ProgramPtr prog; uint64_t identity = 0; const float* base = nullptr; uint32_t baseVersion = 0;
  ProgramPtr hold;   // the program whose prints the note reads: they stay valid while it sounds (prog follows edits)
  bool rebind = false;   // the sound was edited: take the new program's prints at the next control step
  const Patch* P = nullptr;
  std::array<float, NUM_PARAMS> pv;
  int nch = 1; double sr = 48000, dt = 1.0 / 48000;
  uint32_t seed = 1;

  // ---- modulators
  Env amp, mod[2]; Sweep sweep; Lfo lfo[2]; Pattern pat;
  double modOut[2] = {}, lfoOut[2] = {}, ampOut = 0, patGate = 1, pmPrev = 0, pmCur = 0, pmNow = 0, panMod = 0;
  double stepLen = 0.1, cPat = 1, glideK = 1; int ctl = 0;

  // ---- sources
  struct Osc {
    bool on = false; int mode = 0, n = 1; SrcEnv env;
    double ph[8] = {}, drift[8] = {}, fb[8] = {}, fy1[8] = {}, fy2[8] = {}, upan[8] = {}, ugl[8] = {}, ugr[8] = {}, udet[8] = {};
    double phSh = 0, phS2 = 0, syncPh = 0, prevPh = 0, crushHold = 0;
    double pp[48] = {}, pe[48] = {}, pa[48] = {}, pk[48] = {};   // partials: phase, envelope, level, decay per frame
    double cph[6] = {};               // cluster
    NPGen* np = nullptr; float npBuf[CTRL] = {}; int npPos = CTRL;
    // GENDYN
    float gA[8] = {}, gD[8] = {}; int gSeg = 0; double gPos = 0, gCur = 200, ga0 = 0, ga1 = 0; Rng grng{29};
    // sample
    const Buffer* buf = nullptr; double spos[8] = {}; bool sdone[8] = {}; double rateMul = 1;
    struct Grain { bool on = false; int src = 0; double pos = 0, inc = 1, t = 0, len = 1, pl = 0, pr = 0, amp = 1; };
    std::vector<Grain> grains; double gacc = 0; Rng srng{4242}; DCBlock gdcL, gdcR; const Buffer* gbuf[2] = {}; double gmul[2] = {1, 1};
    bool idle() const { return !on || env.silent(); }
  } osc[2];
  struct Noise {
    bool on = false; int type = 0; SrcEnv env; Rng rng{7}; Pink pink; double brown = 0, cph = 0, held = 0; int lfsr = 0x1234;
    double hx = 0.1, hy = 0.1, crk = 0; int crkN = 0; DCBlock dc; double chold = 0; int ccnt = 0; double tilt = 0;
    SVFLin f1, f2; double fg = 0.1, fk = 1.4; double tLen = 0;
  } noise[2];
  struct Click {
    bool on = false; int mode = 0; int imp = -1; Biquad bp; int pulseN = 0; double pulseA = 0;
    double dA = 0, exA = 0, exLPz = 0, exHPz = 0, exTau = 0, detTau = 0, exB = 0, aHpN = 0, mvel = 1; Rng rng{31};
    double kph = 0, kd = 0, kdk = 1;
    int strikes = 0; double sT[8] = {}, sL[8] = {}, sP[8] = {}, burst[2] = {1, 1};
  } click;
  // ---- resonator (mono)
  struct Res {
    bool on = false; int mode = 0;
    double y1[12] = {}, y2[12] = {}, a1[12] = {}, a2[12] = {}, gn[12] = {}, rr[12] = {}, ratio[12] = {}, pe = 0, peK = 1, lastF = -1; DCBlock dc; uint32_t ctr = 0; int nm = 12;
    Delay line[3]; double slp[3] = {}; Biquad lpf[3]; Delay pre; double stilt = 0, fbNow = 0, coef = 1;
    struct ASVF { double c1 = 0, c2 = 0, lp = 0, bp = 0, hp = 0;
      void run(double x, double g, double k) { const double b2 = bp * bp; double ke = k + 0.06 * b2 * b2; if (ke > 4) ke = 4;
        const double a1_ = 1 / (1 + g * (g + ke)), a2_ = g * a1_, a3_ = g * a2_; const double v3 = x - c2, v1 = a1_ * c1 + a2_ * v3, v2 = c2 + a2_ * c1 + a3_ * v3;
        c1 = 2 * v1 - c1; c2 = 2 * v2 - c2; bp = v1; lp = v2; hp = x - ke * v1 - v2; if (!(c1 < 1e3 && c1 > -1e3 && c2 < 1e3 && c2 > -1e3)) c1 = c2 = bp = lp = hp = 0; } } p1, p2;
    double e1 = 0, e2 = 0;
  } res;
  // ---- filter, drive, eq (per channel)
  struct Chan {
    Biquad bq[2]; SVF sv[2]; SVFLin lin[2];
    double crushPh = 1, crushV = 0, adx = 0, adF = 0;   // drive state
    Biquad eq[7]; bool eqOn[7] = {};
    double loopLP = 0;
  } ch[2];
  int fType = 0, fMode = 0, fSlope = 0; bool fOn = false; double fg = 0.1, fk = 1, lpgV = 0, lpgA = 0, lpgR = 0, lpgIn = 1; double cut = 1000; uint32_t lpgCtr = 0;
  bool dOn = false; int dShape = 0, dPos = 0; double dG = 1, dHard = 0, dBias = 0, dMix = 1, dOut = 1, dQ = 65536, dRate = 1, dNorm = 1, dB0 = 0;
  bool eqOn = false;
  // ---- loop
  bool lOn = false; Biquad lBP, lHP; double lAmt = 0, lFeed = 0, lPrev = 0, lDip = 1, lDipNow = 1, lOpen = 0;
  // ---- out
  double gain = 1, levelG = 1, velG = 1;

  // =============================================================== setup
  void allocate(double sampleRate) {   // once, off the audio thread
    sr = sampleRate; dt = 1 / sr;
    for (auto& o : osc) { if (!o.np) o.np = new NPGen(); o.grains.assign(64, Osc::Grain()); }
    for (auto& l : res.line) l.init(8192 * (sr > 50000 ? 2 : 1) + 8);
    res.pre.init((int)(0.09 * sr) + 8);
  }
  ~Voice() { for (auto& o : osc) delete o.np; }
  Voice() = default;
  Voice(const Voice&) = delete; Voice& operator=(const Voice&) = delete;

  double P_(int p) const { return pv[(size_t)p]; }
  bool B_(int p) const { return pv[(size_t)p] > 0.5f; }
  int I_(int p) const { return (int)pv[(size_t)p]; }

  // the frequency of the voice's pitch (semitones) with an oscillator's or the resonator's tuning
  double oscFreq(int o, double st) const {
    const int b = kp::osc(o, kp::OSC1_ON) - kp::OSC1_ON;
    const double tune = P_(b + kp::OSC1_SEMI) + P_(b + kp::OSC1_FINE) / 100;
    if (I_(b + kp::OSC1_PITCH) == 1) return P_(b + kp::OSC1_HZ) * std::exp2((tune + st) / 12);
    return mtof(pitch + tune + st) * P_(b + kp::OSC1_RATIO);
  }
  double resFreq() const {
    if (I_(kp::RES_PITCH) == 1) return P_(kp::RES_HZ) * std::exp2((P_(kp::RES_SEMI) + pmNow) / 12);   // (tune and bend move it too)
    return mtof(pitch + pmNow + P_(kp::RES_SEMI)) * P_(kp::RES_RATIO);
  }

  // start a note. legato: the voice keeps sounding and only moves its pitch (mono, drone)
  void start(const ProgramPtr& pg, const float* liveBase, uint32_t version, int k, double notePitch, double velocity, bool legato, const Shared& S, uint32_t sd) {
    if (legato && active && !killing) { pitchTarget = notePitch; key = k; gate = true; gateT = 0; if (!B_(kp::PLAY_LEGATO) && I_(kp::PLAY_MODE) == PM_MONO) retrigger(S, true); return; }
    prog = pg; hold = pg; identity = pg->identity; base = liveBase; baseVersion = version; P = pg->patch.get();
    std::copy(base, base + NUM_PARAMS, pv.begin());
    sr = S.sr; dt = 1 / sr; seed = sd;
    active = true; gate = true; killing = false; key = k; note = k; vel = clampv(velocity, 0.0, 1.0);
    Rng r(sd * 747796405u + 2891336453u); rnd = r.u();
    keyPitch = notePitch; pitchTarget = notePitch;
    pitch = notePitch;
    t = 0; gateT = 0; silentT = 0;
    choke = I_(kp::OUT_CHOKE); duck = I_(kp::OUT_DUCK);
    nch = stereoNeeded() ? 2 : 1;
    // modulators
    for (int m = 0; m < 2; m++) { mod[m].params(pv.data(), kp::mod(m, kp::MOD1_DELAY), sr); mod[m].trigger(false); }
    amp.params(pv.data(), kp::AMP_DELAY, sr); amp.trigger(false);
    sweep.params(pv.data(), vel);
    for (int l = 0; l < 2; l++) {
      const int b = kp::lfo(l, kp::LFO1_SHAPE);
      const double rate = I_(b + 2) > 0 ? Lfo::syncRate(I_(b + 2), S.bpm) : P_(b + 1);
      lfo[l].start(sd * 31 + (uint32_t)l * 7 + 1, P_(b + 3), B_(b + 4), S.clock, rate, sr);
    }
    stepLen = patStep(S); cPat = 1 - std::exp(-dt / std::max(1e-5, (double)P_(kp::PAT_SMOOTH)));
    if (B_(kp::PAT_ON)) pat.start(*P, pv.data(), stepLen, sd * 13 + 3); else { pat.gate = 1; pat.pan = 0; pat.pitch = 0; }
    patGate = pat.gate; pmPrev = pmCur = pmNow = 0; ctl = 0;
    // sources and chain
    for (int o = 0; o < 2; o++) startOsc(o, r);
    for (int i = 0; i < 2; i++) startNoise(i, sd * 101 + (uint32_t)i * 17 + 1);
    startClick(r);
    startRes();
    for (auto& c : ch) { for (auto& b : c.bq) b.reset(); for (auto& s : c.sv) s.reset(); for (auto& s : c.lin) s.reset(); for (auto& e : c.eq) e.reset(); c.crushPh = 1; c.crushV = 0; c.adx = 0; c.adF = lncoshAsym(0); c.loopLP = 0; }
    lpgV = 0; lPrev = 0; lFeed = 0; lDipNow = 1; lHP.reset(); lBP.reset();
    control(S); pmPrev = pmNow = pmCur; ctl = CTRL;
    controlStep(S);
    strike();
  }
  // a pattern step or a mono retrigger: the click strikes again, the envelopes restart from where they are
  void retrigger(const Shared& S, bool envs) {
    (void)S;
    if (envs) { amp.trigger(true); for (auto& m : mod) m.trigger(true); for (auto& o : osc) o.env.trigger(); for (auto& n : noise) { n.env.trigger(); n.tLen = 0; } }
    strike();
  }
  void patternStrike() {
    if (!B_(kp::PAT_STRIKE)) return;
    amp.trigger(true); for (auto& o : osc) o.env.trigger(); for (auto& n : noise) { n.env.trigger(); n.tLen = 0; }
    strike();
  }
  void release() { gate = false; if (!killing) { amp.release(); for (auto& m : mod) m.release(); } }   // (the MOD envelopes release with the note)
  void kill() { killing = true; gate = false; amp.kill(sr); }

  bool stereoNeeded() const {
    for (int o = 0; o < 2; o++) {
      const int b = kp::osc(o, kp::OSC1_ON) - kp::OSC1_ON;
      if (!B_(b + kp::OSC1_ON)) continue;
      if (P_(b + kp::OSC1_PAN) != 0 && I_(b + kp::OSC1_ROUTE) != R_RES) return true;
      if (I_(b + kp::OSC1_UNISON) > 1 && P_(b + kp::OSC1_SPREAD) > 0) return true;
      if (I_(b + kp::OSC1_MODE) == OSC_SAMPLE && B_(b + kp::OSC1_GRAIN) && P_(b + kp::OSC1_GSPREAD) > 0) return true;
    }
    for (int i = 0; i < 2; i++) { const int b = kp::noise(i, kp::NOISE1_ON) - kp::NOISE1_ON; if (B_(b + kp::NOISE1_ON) && P_(b + kp::NOISE1_PAN) != 0 && I_(b + kp::NOISE1_ROUTE) != R_RES) return true; }
    if (B_(kp::CLICK_ON) && I_(kp::CLICK_MODE) == C_BURST && P_(kp::CLICK_SPREAD) > 0) return true;
    if (B_(kp::CLICK_ON) && P_(kp::CLICK_PAN) != 0 && I_(kp::CLICK_ROUTE) != R_RES && I_(kp::CLICK_MODE) <= C_MALLET) return true;
    return false;
  }
  double patStep(const Shared& S) const {
    const int span = I_(kp::PAT_SPAN);
    if (span == 1) { static const double DIV[7] = {2, 1, 0.5, 0.25, 0.125, 1.0 / 3, 1.0 / 6}; return 60 / std::max(20.0, S.bpm) * DIV[clampv(I_(kp::PAT_DIV), 0, 6)]; }
    if (span == 2) return P_(kp::PLAY_LENGTH) / std::max(1, I_(kp::PAT_STEPS));
    return P_(kp::PAT_TIME);
  }

  void startOsc(int o, Rng& r) {
    Osc& O = osc[o]; const int b = kp::osc(o, kp::OSC1_ON) - kp::OSC1_ON;
    O.on = B_(b + kp::OSC1_ON); if (!O.on) return;
    O.mode = I_(b + kp::OSC1_MODE); O.n = std::max(1, std::min(8, I_(b + kp::OSC1_UNISON)));
    O.env.params(pv.data(), b + kp::OSC1_DELAY, sr); O.env.trigger();
    const double ph0 = P_(b + kp::OSC1_PHASE);
    for (int k = 0; k < 8; k++) { O.ph[k] = k == 0 ? ph0 : std::fmod(ph0 + r.u(), 1.0); O.drift[k] = 0; O.fb[k] = 0; O.fy1[k] = O.fy2[k] = 0; }
    O.phSh = ph0; O.phS2 = ph0 * 0.5; O.syncPh = 0; O.prevPh = ph0; O.crushHold = 0;
    unison(O, b);
    if (O.mode == OSC_PARTIALS) for (int k = 0; k < 48; k++) { O.pp[k] = 0; O.pe[k] = 1; }
    if (O.mode == OSC_CLUSTER) for (int k = 0; k < 6; k++) O.cph[k] = std::fmod(k * 0.37, 1.0);
    if (O.mode == OSC_PROGRAM) { O.np->reset(seed * 7 + 1201 + (uint32_t)o * 1006); O.npPos = CTRL; }
    if (O.mode == OSC_GENDY) {
      O.grng = Rng(seed * 3 + 29 + (uint32_t)o); for (int i = 0; i < 8; i++) { O.gA[i] = (float)(O.grng.u() * 2 - 1); O.gD[i] = (float)O.grng.u(); }
      O.gSeg = 0; O.gPos = 0; O.gCur = 200; O.ga0 = O.gA[0]; O.ga1 = O.gA[1];
    }
    if (O.mode == OSC_SAMPLE) {
      const int src = I_(b + kp::OSC1_SRC);
      bindSample(O, src, sampleIndex(b, src));
      const bool rev = B_(b + kp::OSC1_REVERSE);
      for (int k = 0; k < 8; k++) {
        O.sdone[k] = !O.buf || O.buf->size() < 2;
        if (O.sdone[k]) continue;
        const double L = (double)O.buf->size() - 1;
        double st = P_(b + kp::OSC1_START);
        if (k > 0 && B_(b + kp::OSC1_LOOP)) st = P_(b + kp::OSC1_LSTART) + r.u() * std::max(0.0, P_(b + kp::OSC1_LEND) - P_(b + kp::OSC1_LSTART));
        O.spos[k] = rev ? L * (1 - st) : L * st;
      }
      if (B_(b + kp::OSC1_GRAIN)) { for (auto& g : O.grains) g.on = false; O.gacc = 0; O.srng = Rng(seed * 5 + 4242); O.gdcL.reset(); O.gdcR.reset(); }
    }
  }
  // which of a print's buffers a sample oscillator plays: its index, or the key's (key picks)
  int sampleIndex(int b, int src) const {
    if (!B_(b + kp::OSC1_KEYPICK)) return I_(b + kp::OSC1_INDEX);
    const int c = std::max(1, prog->sampleCount(src)); return ((key % c) + c) % c;
  }
  // the buffers a sample oscillator reads: the print, and for grains the texture they morph into (the haze and the
  // metal into each other; any other print into itself). The chord print plays back as much lower as it was printed up.
  void bindSample(Osc& O, int src, int idx) {
    O.buf = prog->sample(src, idx);
    O.rateMul = src == S_CHORD ? std::exp2(-P->prints.chord.up / 12.0) : 1;
    const bool tex = src == S_HAZE || src == S_METAL;
    O.gbuf[0] = O.buf;
    O.gbuf[1] = src == S_HAZE ? prog->sample(S_METAL, 0) : src == S_METAL ? prog->sample(S_HAZE, 0) : O.buf;
    O.gmul[0] = O.gmul[1] = tex ? 1 : O.rateMul;
  }
  // the sound was edited while this note sounds: its sample oscillators take the new program's prints (another print or
  // generation, or one printed again) at the same point in time, and the note keeps the new program's prints alive
  void rebindSamples() {
    hold = prog;
    for (int o = 0; o < 2; o++) {
      Osc& O = osc[o]; const int b = kp::osc(o, kp::OSC1_ON) - kp::OSC1_ON;
      if (!O.on || O.mode != OSC_SAMPLE) continue;
      const Buffer* old = O.buf; const Buffer* og[2] = {O.gbuf[0], O.gbuf[1]}; const double gm[2] = {O.gmul[0], O.gmul[1]};
      const int src = I_(b + kp::OSC1_SRC);
      bindSample(O, src, sampleIndex(b, src));
      if (O.buf != old) {
        const double sc = old && O.buf ? O.buf->sr / old->sr : 1;
        for (int k = 0; k < 8; k++) {
          if (!O.buf || O.buf->size() < 2) { O.sdone[k] = true; continue; }
          const double L = (double)O.buf->size() - 1;
          O.spos[k] = clampv(O.spos[k] * sc, 0.0, L);
          if (O.spos[k] >= L && !B_(b + kp::OSC1_LOOP)) O.sdone[k] = true;
        }
      }
      for (auto& g : O.grains) {
        if (!g.on || og[g.src] == O.gbuf[g.src]) continue;
        const Buffer* nb = O.gbuf[g.src];
        if (!nb || nb->size() < 128 || !og[g.src]) { g.on = false; continue; }
        const double sc = nb->sr / og[g.src]->sr;
        g.pos = std::min(g.pos * sc, (double)nb->size() - 2); g.inc *= sc * O.gmul[g.src] / gm[g.src];
      }
    }
  }
  // the sound was edited: follow the new program (called by the engine between blocks)
  void follow(const ProgramPtr& pg, const float* liveBase) { prog = pg; base = liveBase; P = pg->patch.get(); rebind = true; }
  void unison(Osc& O, int b) {
    const double det = P_(b + kp::OSC1_DETUNE), spr = P_(b + kp::OSC1_SPREAD);
    for (int k = 0; k < O.n; k++) {
      const double u = O.n > 1 ? (double)k / (O.n - 1) * 2 - 1 : 0;
      O.udet[k] = std::exp2(u * det / 2 / 1200); O.upan[k] = u * spr;
      panGains(O.upan[k], O.ugl[k], O.ugr[k]);
    }
  }
  void startNoise(int i, uint32_t sd) {
    Noise& N = noise[i]; const int b = kp::noise(i, kp::NOISE1_ON) - kp::NOISE1_ON;
    N.on = B_(b + kp::NOISE1_ON); if (!N.on) return;
    N.type = I_(b + kp::NOISE1_TYPE); N.env.params(pv.data(), b + kp::NOISE1_DELAY, sr); N.env.trigger();
    N.rng = Rng(sd); N.pink = Pink(); N.brown = 0; N.cph = 0; N.held = 0; N.lfsr = 0x1234 + (int)(sd & 0xFF); N.hx = 0.1; N.hy = 0.1; N.crk = 0; N.crkN = 0; N.dc.reset();
    N.chold = 0; N.ccnt = 0; N.tilt = 0; N.f1.reset(); N.f2.reset(); N.tLen = 0;
  }
  void startClick(Rng& r) {
    Click& C = click; C.on = B_(kp::CLICK_ON); if (!C.on) return;
    C.mode = I_(kp::CLICK_MODE); C.imp = -1; C.bp.reset(); C.pulseN = 0; C.dA = C.exA = 0; C.exLPz = C.exHPz = 0; C.rng = Rng(seed * 9 + 31);
    C.kph = 0; C.kd = 0; C.strikes = 0; C.burst[0] = C.burst[1] = 1; (void)r;
  }
  void startRes() {
    Res& R = res; R.on = B_(kp::RES_ON); if (!R.on) return;
    R.mode = I_(kp::RES_MODE);
    for (int m = 0; m < 12; m++) { R.y1[m] = R.y2[m] = 0; } R.dc.reset(); R.pe = 1; R.ctr = 0; R.lastF = -1;
    for (int k = 0; k < 3; k++) { R.line[k].clear(); R.slp[k] = 0; R.lpf[k].reset(); } R.pre.clear(); R.stilt = 0; R.fbNow = P_(kp::RES_FB);
    R.p1 = Res::ASVF(); R.p2 = Res::ASVF(); R.e1 = R.e2 = 0;
  }
  // a strike: the click fires (at note-on, at pattern steps marked to strike, at mono retriggers)
  void strike() {
    if (res.on && res.mode == RM_PINGED) { const int w = I_(kp::RES_WHICH); if (w != 1) res.e1 = 1; if (w != 0) res.e2 = 1; }
    Click& C = click; if (!C.on) return;
    const double lvl = P_(kp::CLICK_LEVEL);
    switch (C.mode) {
      case C_IMPULSE: {
        const double tk = P_(kp::CLICK_TONEKEY), f = tk > 0 ? mtof(pitch + pat.pitch + pmNow) * tk : P_(kp::CLICK_TONE);
        C.bp.bp(std::min(f, 16000.0), P_(kp::CLICK_Q), sr); C.imp = 0; C.pulseA = lvl * 3; break;
      }
      case C_PULSE: C.pulseN = std::max(1, (int)std::lround(P_(kp::CLICK_DECAY) * sr)); C.pulseA = lvl * 1.6; break;
      case C_MALLET: {
        const double hard = P_(kp::CLICK_HARD), nz = P_(kp::CLICK_SURFACE);
        C.dA = 1; C.exA = 1; C.mvel = 1;
        C.exTau = std::exp(-1 / (expmap(nz, 0.0004, 0.06) * sr));
        C.detTau = std::exp(-1 / (expmap(1 - hard, 0.0003, 0.003) * sr));
        C.exB = onepoleA(P_(kp::CLICK_TONE), sr);
        const double f0 = res.on ? resFreq() : mtof(pitch);
        C.aHpN = onepoleA(std::max(220.0, f0 * 4), sr); C.pulseA = lvl; break;
      }
      case C_KNOCK: C.kd = P_(kp::CLICK_KDEPTH) * 2; C.kph = 0; C.kdk = std::exp(-T60K / (std::max(0.0005, (double)P_(kp::CLICK_DECAY)) * sr)); break;
      case C_BURST: {
        const int n = std::max(1, std::min(8, I_(kp::CLICK_COUNT)));
        C.strikes = n;
        for (int k = 0; k < n; k++) {
          C.sT[k] = k * P_(kp::CLICK_SPACING);
          C.sL[k] = n > 1 ? 1 - P_(kp::CLICK_RAMP) * (1 - (double)k / (n - 1)) : 1;
          static const double PANS[8] = {-1, 1, 0, -0.5, 0.5, -0.25, 0.25, 0};
          C.sP[k] = P_(kp::CLICK_SPREAD) * PANS[k];
        }
        break;
      }
    }
  }

  // =============================================================== control rate
  void control(const Shared& S) {
    // follow edits and macros of the patch this voice plays
    // (the engine updates `base`; matrix destinations are recomputed from it below)
    if (base) std::copy(base, base + NUM_PARAMS, pv.begin());
    // matrix
    for (const MatrixSlot& m : P->matrix) {
      if (m.src == MS_NONE || m.dst < 0) continue;
      const double s = modSource(m.src, S);
      const ParamInfo& pi = param(m.dst);
      pv[(size_t)m.dst] = pi.clamp((float)pi.fromNorm(pi.toNorm(pv[(size_t)m.dst]) + m.amt * s));
    }
    // envelopes' and sources' parameters (cheap; they follow edits and modulation)
    amp.params(pv.data(), kp::AMP_DELAY, sr);
    for (int m = 0; m < 2; m++) mod[m].params(pv.data(), kp::mod(m, kp::MOD1_DELAY), sr);
    // LFOs
    for (int l = 0; l < 2; l++) {
      const int b = kp::lfo(l, kp::LFO1_SHAPE);
      const double rate = I_(b + 2) > 0 ? Lfo::syncRate(I_(b + 2), S.bpm) : P_(b + 1);
      lfoOut[l] = lfo[l].tick(I_(b), rate, P_(b + 5), CTRL * dt);
    }
    // pitch: glide, bend, tune, matrix pitch from LFOs and envelopes goes through the oscillators' parameters
    pmPrev = pmCur;
    pmCur = P_(kp::PLAY_TUNE) + P_(kp::PLAY_FINE) / 100 + S.bend * P_(kp::PLAY_BEND);
    glideK = P_(kp::PLAY_GLIDE) > 0 ? 1 - std::exp(-dt / P_(kp::PLAY_GLIDE)) : 1;
    // filter
    fOn = B_(kp::FILTER_ON); fType = I_(kp::FILTER_TYPE); fMode = I_(kp::FILTER_MODE); fSlope = I_(kp::FILTER_SLOPE);
    if (fOn) {
      double oct = P_(kp::FILTER_KEY) * (pitch - 60) / 12 + P_(kp::FILTER_ENV) * modOut[0] + P_(kp::FILTER_VEL) * vel + P_(kp::FILTER_RAND) * rnd;
      cut = clampv(P_(kp::FILTER_FREQ) * std::exp2(oct), 10.0, sr * 0.45);
      coefFilter(cut);
      lpgA = 1 - std::exp(-dt / 0.0006); lpgR = 1 - std::exp(-T60K * dt / std::max(0.005, (double)P_(kp::FILTER_LPG))); lpgIn = dbtoa(P_(kp::FILTER_GAIN));
    }
    // drive
    dOn = B_(kp::DRIVE_ON);
    if (dOn) {
      dShape = I_(kp::DRIVE_SHAPE); dPos = I_(kp::DRIVE_POS); dG = 0.5 * std::pow(60.0, P_(kp::DRIVE_AMT)); dHard = P_(kp::DRIVE_HARD);
      dBias = P_(kp::DRIVE_BIAS) * 0.5; dMix = P_(kp::DRIVE_MIX); dOut = dbtoa(P_(kp::DRIVE_OUT));
      dQ = P_(kp::DRIVE_BITS) < 15.99 ? std::exp2(P_(kp::DRIVE_BITS) - 1) : 0; dRate = std::min(1.0, P_(kp::DRIVE_RATE) / sr);
      dB0 = shapeRaw(0); dNorm = 1 / std::max(0.05, std::fabs(shapeRaw(1) - dB0));
      if (dShape == D_FOLD) dNorm = 1;
    }
    // eq
    eqOn = B_(kp::EQ_ON);
    if (eqOn) coefEq();
    // loop
    lOn = B_(kp::LOOP_ON);
    if (lOn) {
      double f = P_(kp::LOOP_FREQ);
      if (B_(kp::LOOP_KEY)) { const double fk = mtof(pitch + pmNow); f = fk / (1 + 0.11 * std::pow(165 / fk, 2.1)); }
      lBP.bp(clampv(f, 30.0, sr * 0.4), P_(kp::LOOP_Q), sr); lHP.hp(130, 0.7, sr);
      const double open = P_(kp::LOOP_OPEN); const bool isOpen = open > 0 ? t < open : gate;
      const double target = isOpen ? P_(kp::LOOP_GAIN) : 0;
      lFeed += (target - lFeed) * (1 - std::exp(-CTRL * dt / (target > lFeed ? 0.02 : 0.08)));
      lAmt = lFeed * lFeed * 2.5;
      const double dipT = isOpen ? 1 - P_(kp::LOOP_DIP) * (1 - (1 - vel) * 0) : 1;
      lDipNow += (dipT - lDipNow) * (1 - std::exp(-CTRL * dt / (isOpen ? 0.005 : 0.05)));
    }
    // out
    levelG = dbtoa(P_(kp::AMP_LEVEL)); velG = 1 - P_(kp::AMP_VEL) * (1 - vel); gain = levelG * velG;
    stepLen = patStep(S); cPat = 1 - std::exp(-dt / std::max(1e-5, (double)P_(kp::PAT_SMOOTH)));
  }
  double modSource(int s, const Shared& S) const {
    switch (s) {
      case MS_VEL: return vel;
      case MS_KEY: return (keyPitch - 60) / 12;
      case MS_WHEEL: return S.wheel;
      case MS_AFTER: return S.after;
      case MS_BEND: return S.bend;
      case MS_MOD1: return modOut[0];
      case MS_MOD2: return modOut[1];
      case MS_LFO1: return lfoOut[0];
      case MS_LFO2: return lfoOut[1];
      case MS_PAT: return patGate;
      case MS_RAND: return rnd;
      case MS_AMP: return ampOut;
      default: return 0;
    }
  }
  void coefFilter(double f) {
    if (fType == F_CLEAN) {
      const double q = P_(kp::FILTER_Q), g = P_(kp::FILTER_GAIN);
      for (int c = 0; c < nch; c++) for (int s = 0; s < 2; s++) {
        Biquad& b = ch[c].bq[s]; const double qq = s == 0 ? q : 0.7071;
        switch (fMode) {
          case FM_LP: b.lp(f, qq, sr); break; case FM_HP: b.hp(f, qq, sr); break; case FM_BP: b.bp(f, s == 0 ? q : std::max(0.5, q), sr); break;
          case FM_NOTCH: b.notch(f, q, sr); break; case FM_PEAK: b.peak(f, q, g, sr); break;
          case FM_LSHELF: b.shelf(f, g, false, sr); break; default: b.shelf(f, g, true, sr);
        }
      }
    } else {
      if (fType != F_LPG) fg = svfG(f, sr);   // (the gate sets its own cutoff, from its vactrol, every few frames)
      fk = std::max(0.005, 2 * (1 - (double)P_(kp::FILTER_RES)));
    }
  }
  void coefEq() {
    for (int c = 0; c < nch; c++) {
      Chan& C = ch[c];
      const double hp = P_(kp::EQ_HP);
      C.eqOn[0] = hp > 10.5; if (C.eqOn[0]) C.eq[0].hp(hp, I_(kp::EQ_HPS) ? 0.5412 : 0.7071, sr);
      C.eqOn[1] = C.eqOn[0] && I_(kp::EQ_HPS) == 1; if (C.eqOn[1]) C.eq[1].hp(hp, 1.3065, sr);
      C.eqOn[2] = std::fabs(P_(kp::EQ_LOWG)) > 0.05; if (C.eqOn[2]) C.eq[2].shelf(P_(kp::EQ_LOWF), P_(kp::EQ_LOWG), false, sr);
      C.eqOn[3] = std::fabs(P_(kp::EQ_P1G)) > 0.05; if (C.eqOn[3]) C.eq[3].peak(P_(kp::EQ_P1F), P_(kp::EQ_P1Q), P_(kp::EQ_P1G), sr);
      C.eqOn[4] = std::fabs(P_(kp::EQ_P2G)) > 0.05; if (C.eqOn[4]) C.eq[4].peak(P_(kp::EQ_P2F), P_(kp::EQ_P2Q), P_(kp::EQ_P2G), sr);
      C.eqOn[5] = std::fabs(P_(kp::EQ_HIGHG)) > 0.05; if (C.eqOn[5]) C.eq[5].shelf(P_(kp::EQ_HIGHF), P_(kp::EQ_HIGHG), true, sr);
      C.eqOn[6] = P_(kp::EQ_LP) < 19900; if (C.eqOn[6]) C.eq[6].lp(P_(kp::EQ_LP), 0.7071, sr);
    }
  }

  // =============================================================== audio
  static double lncoshAsym(double x) { const double a = std::fabs(x + 0.25); return a + std::log1p(std::exp(-2 * a)) - LN2 - x * std::tanh(0.25); }
  double shapeRaw(double x) const {   // the drive's curve, before normalisation (bias included)
    const double u = dG * x + dBias;
    switch (dShape) {
      case D_ASYM: return std::tanh(u + 0.25) - std::tanh(0.25);
      case D_FOLD: return std::sin(u);
      case D_CLIP: return clampv(u, -1.0, 1.0);
      case D_TRANSFORMER: { const double y = ftanh(u + 0.12) - ftanh(0.12); return y + 0.15 * y * y; }
      default: return ftanh(u);
    }
  }
  double drive(double x, Chan& C) {
    double y;
    if (dShape == D_ASYM) {   // first-order antiderivative anti-aliasing (the Antilope clipper)
      const double u = dG * x + dBias, F = lncoshAsym(u), d = u - C.adx;
      y = std::fabs(d) > 1e-5 ? (F - C.adF) / d : std::tanh(0.5 * (u + C.adx) + 0.25) - std::tanh(0.25);
      C.adx = u; C.adF = F; y = (y - dB0) * dNorm;
    } else y = (shapeRaw(x) - dB0) * dNorm;
    if (dHard > 0) y = (1 - dHard) * y + dHard * clampv(dG * x, -1.0, 1.0);
    y = (1 - dMix) * x + dMix * y;
    if (dRate < 1) { C.crushPh += dRate; if (C.crushPh >= 1) { C.crushPh -= 1; C.crushV = y; } y = C.crushV; }
    if (dQ > 0) y = std::floor(y * dQ + 0.5) / dQ;
    return y * dOut;
  }
  double filter(double x, Chan& C, double lpg) {
    if (fType == F_CLEAN) { double y = C.bq[0].run(x); if (fSlope == 1 && fMode <= FM_HP) y = C.bq[1].run(y); return y; }
    if (fType == F_LPG) { C.sv[0].run(x, fg, fk); return C.sv[0].lp * lpg; }
    SVF& s1 = C.sv[0]; s1.run(x, fg, fk);
    double y;
    switch (fMode) { case FM_BP: y = s1.bp * fk; break; case FM_HP: y = s1.hp; break; case FM_NOTCH: y = s1.lp + s1.hp; break; case FM_PEAK: y = s1.lp - s1.hp; break; default: y = s1.lp; }
    if (fSlope == 1) { SVF& s2 = C.sv[1]; s2.run(y, fg, 1.414); y = fMode == FM_HP ? s2.hp : fMode == FM_BP ? s2.bp * 1.414 : s2.lp; }
    return y;
  }
  double eq(double x, Chan& C) { for (int i = 0; i < 7; i++) if (C.eqOn[i]) x = C.eq[i].run(x); return x; }

  // one oscillator frame: adds its output (main into acc[route], subs into the amp bus)
  void oscFrame(int o, double st, double kfac, double* outL, double* outR, double& sub) {
    Osc& O = osc[o]; const int b = kp::osc(o, kp::OSC1_ON) - kp::OSC1_ON;
    const double e = O.env.tick(dt) * P_(b + kp::OSC1_LEVEL);
    if (e <= 0 && (O.env.stage() == Env::DELAY || O.env.silent())) { *outL = *outR = 0; return; }
    const double sw = P_(b + kp::OSC1_SWEEP);
    const double f = oscFreq(o, st * sw + pat.pitch + pmNow) * (o == 0 ? kfac : 1);
    double L = 0, R = 0, y0 = 0;
    const bool stereo = nch == 2;
    switch (O.mode) {
      case OSC_DCO: case OSC_WAVE: case OSC_FM: {
        const int wave = I_(b + kp::OSC1_WAVE); const double shape = P_(b + kp::OSC1_SHAPE), fm = P_(b + kp::OSC1_SELFFM), beta = P_(b + kp::OSC1_BETA);
        const std::vector<float>* tab = O.mode == OSC_WAVE && prog->wave[o] ? &prog->wave[o]->forFreq(f, sr) : nullptr;
        for (int k = 0; k < O.n; k++) {
          // drift: a slow random walk (about a second) of up to 20 cents
          if (P_(b + kp::OSC1_DRIFT) > 0) { O.drift[k] = clampv(O.drift[k] * 0.99998 + O.grng.b() * 0.0038, -1.0, 1.0); }
          const double fk = f * O.udet[k] * (1 + O.drift[k] * P_(b + kp::OSC1_DRIFT) * 0.0116);
          const double dtp = std::min(0.45, fk * dt);
          double p = O.ph[k] + dtp; if (p >= 1) p -= std::floor(p); O.ph[k] = p;
          double y;
          if (O.mode == OSC_FM) { y = std::sin(TAU * p + beta * 0.5 * (O.fy1[k] + O.fy2[k])); O.fy2[k] = O.fy1[k]; O.fy1[k] = y; }
          else if (tab) { const double q = p * Wavetable::LEN; const int i = (int)q; const double fr = q - i; y = (*tab)[(size_t)i] + ((*tab)[(size_t)i + 1] - (*tab)[(size_t)i]) * fr; }
          else y = dco(wave, p, dtp, shape, fm, O.fb[k]);
          if (k == 0) y0 = p;
          if (stereo) { L += y * O.ugl[k]; R += y * O.ugr[k]; } else L += y;
        }
        if (O.n > 1) { const double nn = 1 / std::sqrt((double)O.n); L *= nn; R *= nn; }
        break;
      }
      case OSC_PARTIALS: {
        const int np = std::min(48, I_(b + kp::OSC1_PARTS)); const double str = P_(b + kp::OSC1_STRETCH);
        for (int n = 1; n <= np; n++) {
          const double fn = f * n * (1 + str * n * n); if (fn > sr * 0.45) break;
          double& ph = O.pp[n - 1]; ph += fn * dt; ph -= std::floor(ph);
          O.pe[n - 1] *= O.pk[n - 1];
          L += std::sin(TAU * ph) * O.pa[n - 1] * O.pe[n - 1];
        }
        y0 = O.pp[0];
        break;
      }
      case OSC_CLUSTER: {
        static const double SETS[4][6] = {{1, 1.4471, 1.617, 1.9265, 2.5028, 2.6637}, {1, 800.0 / 540, 1, 1, 1, 1}, {1, 1.5, 2.5, 3.5, 5.5, 6.5}, {1, 1.5, 2.25, 3.375, 5.0625, 7.59375}};
        const int set = clampv(I_(b + kp::OSC1_CSET), 0, 3); const int n = set == 1 ? 2 : std::max(1, std::min(6, I_(b + kp::OSC1_CCOUNT)));
        for (int j = 0; j < n; j++) { const double d = std::min(0.45, f * SETS[set][j] * dt); double q = O.cph[j] + d; if (q >= 1) q -= 1; O.cph[j] = q; L += sqrBL(q, d); }
        L /= n; y0 = O.cph[0];
        break;
      }
      case OSC_PROGRAM: {
        if (O.npPos >= CTRL) {
          const int pg = clampv(I_(b + kp::OSC1_PROG), 0, 19); const double xk = P_(b + kp::OSC1_XKEY);
          double X = P_(b + kp::OSC1_X); if (xk > 0 && npTonal(pg)) X = X + (npX(pg, f) - X) * xk;
          O.np->gen(pg, clampv(X, 0.0, 1.0), clampv((double)P_(b + kp::OSC1_Y), 0.0, 1.0), O.npBuf, CTRL, sr);
          const double nrm = npNorm(pg); for (int i = 0; i < CTRL; i++) O.npBuf[i] = (float)(O.npBuf[i] * nrm);
          O.npPos = 0;
        }
        L = O.npBuf[O.npPos++];
        break;
      }
      case OSC_GENDY: {
        const double maxf = std::max(f, 2.0), minf = std::max(1.0, maxf / std::exp2(std::max(0.05, (double)P_(b + kp::OSC1_GRANGE))));
        const double minD = sr / (maxf * 8), maxD = sr / (minf * 8);
        if (O.gPos >= O.gCur) {
          auto cauchy = [&] { double v = std::tan(2.4 * (O.grng.u() - 0.5)); v = clampv(v, -2.0, 2.0); return v * 0.5; };
          auto refl = [](double x, double lo, double hi) { if (x > hi) x = 2 * hi - x; if (x < lo) x = 2 * lo - x; if (x > hi || x < lo) x = lo + (hi - lo) * 0.5; return x; };
          O.gSeg = (O.gSeg + 1) % 8; O.gA[O.gSeg] = (float)refl(O.gA[O.gSeg] + P_(b + kp::OSC1_GAMP) * cauchy(), -1, 1);
          O.gD[O.gSeg] = (float)refl(O.gD[O.gSeg] + P_(b + kp::OSC1_GDUR) * cauchy(), 0, 1);
          O.gCur = minD + O.gD[O.gSeg] * (maxD - minD); O.gPos = 0; O.ga0 = O.gA[O.gSeg]; O.ga1 = O.gA[(O.gSeg + 1) % 8];
        }
        L = O.ga0 + (O.ga1 - O.ga0) * (O.gPos / O.gCur); O.gPos++;
        break;
      }
      case OSC_SAMPLE: {
        if (B_(b + kp::OSC1_GRAIN)) { grainFrame(O, b, f, L, R); y0 = 0; break; }
        if (!O.buf) break;
        const Buffer& B = *O.buf; const double Ln = (double)B.size() - 1;
        const double rate = (B_(b + kp::OSC1_TRACK) ? f / mtof(P_(b + kp::OSC1_ROOT)) : std::exp2((P_(b + kp::OSC1_SEMI) + P_(b + kp::OSC1_FINE) / 100 + st * sw + pat.pitch + pmNow) / 12) * P_(b + kp::OSC1_RATIO)) * O.rateMul * B.sr / sr;
        const bool loop = B_(b + kp::OSC1_LOOP), rev = B_(b + kp::OSC1_REVERSE);
        const double ls = clampv((double)P_(b + kp::OSC1_LSTART), 0.0, 1.0) * Ln, le = std::max(ls + 8, clampv((double)P_(b + kp::OSC1_LEND), 0.0, 1.0) * Ln);
        for (int k = 0; k < O.n; k++) {
          if (O.sdone[k]) continue;
          double& pos = O.spos[k]; const int i = (int)pos; const double fr = pos - i;
          const double y = B.at(0, (size_t)i) + (B.at(0, (size_t)std::min((double)i + 1, Ln)) - B.at(0, (size_t)i)) * fr;
          if (stereo) { L += y * O.ugl[k]; R += y * O.ugr[k]; } else L += y;
          const double inc = rate * O.udet[k];
          pos += rev ? -inc : inc;
          if (loop) { if (!rev && pos >= le) pos -= (le - ls); if (rev && pos < ls) pos += (le - ls); }
          else if (pos >= Ln || pos < 0) O.sdone[k] = true;
        }
        if (O.n > 1) { const double nn = 1 / std::sqrt((double)O.n); L *= nn; R *= nn; }
        break;
      }
    }
    // texture: sync, shadow, fold, warp, bits (on the oscillator's sum)
    auto tex = [&](double y) {
      const double sy = P_(b + kp::OSC1_SYNC);
      if (sy > 0.001) { y = y * (1 - 0.6 * sy) + std::sin(TAU * O.syncPh) * sy * 0.85; }
      const double sh = P_(b + kp::OSC1_SHADOW);
      if (sh > 0.001) y = y * (1 - 0.5 * sh) + std::sin(TAU * O.phSh) * sh;
      const double fo = P_(b + kp::OSC1_FOLD);
      if (fo > 0.002) { const double yf = std::sin(y * (1 + 7.5 * fo) * 2.1205750); y += P_(b + kp::OSC1_FOLDMIX) * (yf - y); }
      const double wa = P_(b + kp::OSC1_WARP);
      if (wa > 0.002) { const double wg = 1 + 14 * wa * wa, wb = 0.35 * wa; y = (ftanh(wg * y + wb) - ftanh(wb)) / std::max(0.5, ftanh(wg)); }
      const double bits = P_(b + kp::OSC1_BITS);
      if (bits < 15.99) { const double q = std::exp2(bits); y = std::floor(y * q + 0.5) / q; }
      return y;
    };
    if (P_(b + kp::OSC1_SYNC) > 0.001) { const double base_ = O.mode == OSC_DCO ? y0 : O.ph[0]; if (base_ < O.prevPh) O.syncPh = 0; O.syncPh += (1.5 + 2.5 * P_(b + kp::OSC1_SYNC)) * f * 1.013 * dt; O.syncPh -= std::floor(O.syncPh); O.prevPh = base_; }
    if (P_(b + kp::OSC1_SHADOW) > 0.001) { O.phSh += (f + P_(b + kp::OSC1_SHADOWHZ)) * dt; O.phSh -= std::floor(O.phSh); }
    L = tex(L); if (stereo) R = O.n > 1 || O.mode == OSC_SAMPLE ? tex(R) : L;
    // subs: clean sines at the note and an octave under, straight to the amp
    const double s1 = P_(b + kp::OSC1_SUB), s2 = P_(b + kp::OSC1_SUB2);
    if (s1 > 0 || s2 > 0) { O.phS2 += f * 0.5 * dt; O.phS2 -= std::floor(O.phS2); sub += (s1 * std::sin(TAU * (O.mode == OSC_DCO ? O.ph[0] : O.phS2 * 2)) + s2 * std::sin(TAU * O.phS2)) * e; }
    *outL = L * e; *outR = (stereo ? R : L) * e;
  }
  static double dco(int wave, double p, double dtp, double shape, double fm, double& fb) {
    switch (wave) {
      case W_SINE: { const double y = std::sin(TAU * p + 2.5 * fm * fb); fb = (fb + y) * 0.5; return y; }
      case W_TRI: return triBL(p, dtp);
      case W_SAW: return sawBL(p, dtp);
      case W_SQUARE: return sqrBL(p, dtp);
      case W_PULSE: return pulseBL(p, dtp, 0.5 - 0.45 * shape);
      default: {   // the Betonhart morph: sine > triangle > saw > narrow pulse
        double q = p + 0.25; if (q >= 1) q -= 1; const double tri = 1 - 4 * std::fabs(q - 0.5);
        if (shape < 0.3333) { const double s = std::sin(TAU * p + 2.5 * fm * fb); fb = (fb + s) * 0.5; return lerp(s, tri, shape * 3); }
        const double saw = 2 * p - 1 - polyblep(p, dtp);
        if (shape < 0.6667) return lerp(tri, saw, (shape - 0.3333) * 3);
        const double bb = (shape - 0.6667) * 3, w = 0.5 - 0.42 * bb; double pw = p - w; if (pw < 0) pw += 1;
        const double pul = (p < w ? 1 : -1) + polyblep(p, dtp) - polyblep(pw, dtp) - (2 * w - 1);
        return lerp(saw, pul, std::min(1.0, bb * 2.5));
      }
    }
  }
  void grainFrame(Osc& O, int b, double f, double& L, double& R) {
    const double sizeN = expmap(P_(b + kp::OSC1_GSIZE), 0.012, 0.55), dens = expmap(P_(b + kp::OSC1_GDENS), 3, 90), blur = P_(b + kp::OSC1_GBLUR);
    const double spread = P_(b + kp::OSC1_GSPREAD), per = sr / dens, pitchOct = std::log2(std::max(1e-3, f / mtof(P_(b + kp::OSC1_ROOT)))) * (B_(b + kp::OSC1_TRACK) ? 1 : 0);
    O.gacc += 1;
    if (O.gacc >= per) {
      O.gacc -= per;
      for (auto& g : O.grains) if (!g.on) {
        const int src = O.srng.u() < P_(b + kp::OSC1_GMORPH) ? 1 : 0; const Buffer* bf = O.gbuf[src];
        if (!bf || bf->size() < 128) break;
        const double Lb = (double)bf->size(), jit = blur * 0.45 * sr;
        g.on = true; g.src = src; g.pos = clampv(P_(b + kp::OSC1_START) * Lb + O.srng.b() * jit, 0.0, Lb - 4); g.t = 0;
        g.len = std::max(64.0, sizeN * sr * lerp(1, 0.35 + O.srng.u() * 1.6, blur)); g.inc = std::exp2(pitchOct + O.srng.b() * blur * 0.35) * bf->sr / sr * O.gmul[src];
        const double pn = 0.5 + O.srng.b() * 0.5 * spread; g.pl = std::cos(pn * 1.5708); g.pr = std::sin(pn * 1.5708); g.amp = 0.8 + O.srng.u() * 0.4;
        break;
      }
    }
    double sl = 0, s2 = 0;
    for (auto& g : O.grains) {
      if (!g.on) continue;
      const Buffer& bf = *O.gbuf[g.src]; const size_t Lb = bf.size(); size_t ip = (size_t)g.pos; const double fr = g.pos - (double)ip; if (ip >= Lb - 1) ip = ip % (Lb - 1);
      const double a = bf.at(0, ip), bb = bf.at(0, ip + 1 >= Lb ? 0 : ip + 1), s = (a + (bb - a) * fr) * g.amp, w = 0.5 - 0.5 * std::cos(TAU * g.t / g.len);
      sl += s * w * g.pl; s2 += s * w * g.pr; g.pos += g.inc; if (g.pos >= (double)Lb) g.pos -= (double)Lb;
      g.t++; if (g.t >= g.len) g.on = false;
    }
    const double wet = 1.9 / std::sqrt(dens / 12 + 1);
    L = O.gdcL.run(sl * wet); R = O.gdcR.run(s2 * wet);
    if (nch == 1) L = (L + R) * 0.7071;
  }
  double noiseFrame(int i) {
    Noise& N = noise[i]; const int b = kp::noise(i, kp::NOISE1_ON) - kp::NOISE1_ON;
    const double len = P_(b + kp::NOISE1_LEN);
    if (len > 0) { N.tLen += dt; if (N.tLen > len) return 0; }
    const double e = N.env.tick(dt) * P_(b + kp::NOISE1_LEVEL);
    double x;
    switch (N.type) {
      case N_PINK: x = N.pink.run(N.rng.b()); break;
      case N_BROWN: { const double bk = TAU * 30 * dt; N.brown = (N.brown + bk * N.rng.b()) / (1 + bk); x = N.brown * 7; break; }
      case N_LFSR: {
        N.cph += P_(b + kp::NOISE1_CLOCK) * dt;
        if (N.cph >= 1) { N.cph -= std::floor(N.cph); const int l0 = N.lfsr, bit = (l0 ^ (l0 >> 1)) & 1; N.lfsr = (l0 >> 1) | (bit << 14); N.held = (N.lfsr & 1) ? 1 : -1; }
        x = N.held; break;
      }
      case N_HENON: {
        const double ch_ = P_(b + kp::NOISE1_CHAOS), a = 1.0 + 0.42 * ch_, nx = 1 - a * N.hx * N.hx + N.hy; N.hy = 0.3 * N.hx; N.hx = clampv(nx, -2.0, 2.0);
        x = N.dc.run(0.6 * clampv(N.hx * 0.7, -1.0, 1.0) + 0.4 * N.rng.b() * ch_); break;
      }
      case N_CRACKLE: {
        if (N.crkN <= 0) { N.crkN = (int)(1 + N.rng.u() * expmap(1 - P_(b + kp::NOISE1_CHAOS), 4, 900)); N.crk = N.rng.b(); }
        N.crkN--; N.crk *= 0.86; x = N.dc.run(N.crk); break;
      }
      case N_DUST: x = N.rng.u() < P_(b + kp::NOISE1_DENSITY) * dt ? (N.rng.u() < 0.5 ? -1 : 1) * (0.4 + 0.6 * N.rng.u()) : 0; break;
      default: x = N.rng.b();
    }
    const double tl = P_(b + kp::NOISE1_TILT);
    if (tl != 0) { N.tilt += (x - N.tilt) * 0.08; x += (tl < 0 ? -3 * tl : -1.1 * tl) * N.tilt; }
    const double cr = P_(b + kp::NOISE1_CRUSH);
    if (cr > 0.01) { if (N.ccnt <= 0) { N.chold = x; N.ccnt = 1 + (int)std::floor(cr * cr * 40); } N.ccnt--; const double q = std::exp2(15 - std::floor(cr * 11)); x = std::floor(N.chold * q + 0.5) / q; }
    const int ft = I_(b + kp::NOISE1_FTYPE);
    if (ft > 0) {
      const double g = svfG(P_(b + kp::NOISE1_FFREQ), sr), k = 1 / std::max(0.3, (double)P_(b + kp::NOISE1_FQ));
      N.f1.run(x, g, k); x = ft == 1 ? N.f1.lp : ft == 2 ? N.f1.bp * k : N.f1.hp;
      if (I_(b + kp::NOISE1_FSLOPE) == 1) { N.f2.run(x, g, 1.414); x = ft == 1 ? N.f2.lp : ft == 2 ? N.f2.bp * 1.414 : N.f2.hp; }
    }
    return x * e;
  }
  // the click's audio (impulse, pulse, mallet); the knock and the burst act on OSC 1 and on the amp instead
  double clickFrame() {
    Click& C = click; double x = 0;
    if (C.mode == C_IMPULSE) {
      static const double IMP[4] = {1, -0.7, 0.4, -0.2};
      const double in = (C.imp >= 0 && C.imp < 4) ? IMP[C.imp] * C.pulseA : 0; if (C.imp >= 0 && C.imp < 4) C.imp++;
      x = C.bp.run(in);
    } else if (C.mode == C_PULSE) { if (C.pulseN > 0) { x = C.pulseA * vel; C.pulseN--; } }
    else if (C.mode == C_MALLET) {
      if (C.dA > 1e-6 || C.exA > 1e-5) {
        const double nzr = C.rng.b(); C.exHPz = nzr + C.aHpN * (C.exHPz - nzr); const double hpn = nzr - C.exHPz;
        const double in = C.dA + hpn * P_(kp::CLICK_SURFACE) * C.exA * 1.6;
        C.exLPz = in + C.exB * (C.exLPz - in); x = C.exLPz * vel * C.pulseA;
        C.dA *= C.detTau; C.exA *= C.exTau;
      }
    }
    return x;
  }
  // the burst's gain (per channel) at time t
  void burstGain(double tt) {
    Click& C = click; double gl = 0, gr = 0;
    const double tau = std::max(1e-4, (double)P_(kp::CLICK_DECAY)) / T60K, tail = std::max(1e-4, (double)P_(kp::CLICK_TAIL)) / T60K;
    const double hd = clampv((double)P_(kp::CLICK_HARD), 0.0, 1.0), at = std::max(1e-5, 0.003 * (1 - hd)), ah = 0.002 * (1 - hd);
    for (int k = 0; k < C.strikes; k++) {
      const double u = tt - C.sT[k]; if (u < 0) continue;
      const double a = u < at ? u / at : u < at + ah ? 1 : std::exp(-(u - at - ah) / (k == C.strikes - 1 ? tail : tau));
      const double v = a * C.sL[k];
      if (nch == 2) { double l, r; panGains(C.sP[k], l, r); gl += v * l; gr += v * r; } else gl += v;
    }
    const double D = std::min(1.0, (double)P_(kp::CLICK_LEVEL));
    C.burst[0] = (1 - D) + D * gl; C.burst[1] = (1 - D) + D * (nch == 2 ? gr : gl);
  }
  double resFrame(double x, double f0, double ret) {
    Res& R = res;
    switch (R.mode) {
      case RM_MODAL: {
        const double bend = P_(kp::RES_BEND);
        R.pe *= R.peK;
        if ((R.ctr++ & 7) == 0) {
          const double f = f0 * std::exp2(bend * R.pe);
          if (std::fabs(f - R.lastF) > 1e-6 * f0 || R.pe > 1e-4) modalCoefs(f);
        }
        double s = 0;
        for (int m = 0; m < R.nm; m++) { const double yy = R.a1[m] * R.y1[m] - R.a2[m] * R.y2[m] + R.gn[m] * x; R.y2[m] = R.y1[m]; R.y1[m] = yy; s += yy; }
        (void)0;
        return ftanh(R.dc.run(s) * 0.0013 * P_(kp::RES_LEVEL)) + ret * P_(kp::RES_LEVEL);
      }
      case RM_COMB: {
        R.pre.write(x); const double pre = P_(kp::RES_PRE), exc = pre > 0 ? R.pre.read(std::max(1.0, pre * sr)) : x;
        const double cutT = P_(kp::RES_CUT); if (cutT > 0 && t >= cutT) R.fbNow = 0; else R.fbNow = P_(kp::RES_FB);
        const double bendT = std::max(1e-3, (double)P_(kp::RES_BENDT)), bend = 1 + P_(kp::RES_BEND) * 0.5 * std::exp(-t / bendT);
        const int nl = std::max(1, std::min(3, I_(kp::RES_LINES)));
        const double per = sr / std::max(1.0, f0), rs[3] = {1, P_(kp::RES_R2), P_(kp::RES_R3)};
        double acc = 0;
        for (int k = 0; k < nl; k++) {
          const double d = clampv(per * rs[k] / bend, 2.0, (double)R.line[k].n - 4);
          const double rr = R.line[k].read(d);
          acc += rr;
          double fbv = rr * R.fbNow;
          if (I_(kp::RES_LOOPS) == 1) fbv = R.lpf[k].run(fbv); else R.slp[k] += (fbv - R.slp[k]) * R.coef, fbv = R.slp[k];
          R.line[k].write(fbv + exc);
        }
        acc /= nl;
        const double tone = P_(kp::RES_TONE);
        if (tone != 0) { R.stilt += (acc - R.stilt) * 0.08; acc += tone < 0 ? -2 * tone * R.stilt : -tone * R.stilt; }
        return (acc + ret) * P_(kp::RES_LEVEL);
      }
      default: {   // the pinged pair (Antilope)
        const double rr = P_(kp::RES_RES), kq = rr < 0.95 ? 1 / (0.6 * std::pow(400.0, rr / 0.95)) : 0.0041667 - (rr - 0.95) * 0.5;
        const double dk = std::exp(-dt / std::max(0.003, (double)P_(kp::RES_DTIME))), fmax = sr * 0.42;
        double f1 = f0, f2 = f0 * P_(kp::RES_F2);
        if (R.e1 > 1e-4) { f1 *= std::exp2(P_(kp::RES_DROP1) * R.e1); R.e1 *= dk; }
        if (R.e2 > 1e-4) { f2 *= std::exp2(P_(kp::RES_DROP2) * R.e2); R.e2 *= dk; }
        const double g1 = std::tan(PI * clampv(f1, 8.0, fmax) * dt), g2 = std::tan(PI * clampv(f2, 8.0, fmax) * dt);
        const int which = I_(kp::RES_WHICH); const double nz = click.rng.b() * 1e-5;
        R.p1.run((which != 1 ? x : 0) + nz, g1, kq); R.p2.run((which != 0 ? x : 0) - nz, g2, kq);
        const double n1 = P_(kp::RES_BLEND1), n2 = P_(kp::RES_BLEND2);
        return (((1 - n1) * R.p1.lp + n1 * R.p1.hp + (1 - n2) * R.p2.lp + n2 * R.p2.hp) * 0.6 + ret) * P_(kp::RES_LEVEL);
      }
    }
  }
  void modalLaws() {   // the modes' ratios, decays and levels (control rate)
    static const double MEMBRANE[12] = {1, 1.593, 2.135, 2.295, 2.653, 2.917, 3.155, 3.5, 3.598, 3.652, 4.06, 4.23};
    Res& R = res; R.nm = std::max(1, std::min(12, I_(kp::RES_MODES)));
    const double dec = P_(kp::RES_DECAY) / T60K, damp = P_(kp::RES_DAMP), timbre = P_(kp::RES_TIMBRE), strct = P_(kp::RES_STRUCT);
    for (int m = 0; m < R.nm; m++) {
      R.ratio[m] = lerp(m + 1, MEMBRANE[m], strct);
      const double dtm = std::max(0.004, dec * std::exp(-m * (0.12 + damp * 0.55)));
      R.rr[m] = std::exp(-1 / (dtm * sr)); R.gn[m] = std::pow(1.0 / (1 + m), 0.55 + (1 - timbre) * 1.6);
    }
  }
  void modalCoefs(double f0) {   // the modes' tuning (every 8 frames while the bend moves)
    Res& R = res; R.lastF = f0; const double nyq = sr * 0.47;
    for (int m = 0; m < R.nm; m++) {
      const double f = f0 * R.ratio[m];
      if (f >= nyq || f < 4) { R.a1[m] = 0; R.a2[m] = 0; continue; }
      R.a1[m] = 2 * R.rr[m] * std::cos(TAU * f * dt); R.a2[m] = R.rr[m] * R.rr[m];
    }
    for (int m = 0; m < R.nm; m++) if (f0 * R.ratio[m] >= nyq || f0 * R.ratio[m] < 4) R.gn[m] = 0;
  }

  // render n frames (n <= the engine's block) into the buses; returns false once the voice has ended
  bool render(int n, const Buses& out, int off, const Shared& S) {
    if (!active) return false;
    double frameL[2];
    for (int i = 0; i < n; i++) {
      if (--ctl <= 0) { controlStep(S); ctl = CTRL; }
      pmNow = pmPrev + (pmCur - pmPrev) * (double)(CTRL - ctl) / CTRL;
      // glide (mono)
      if (pitch != pitchTarget) { pitch += (pitchTarget - pitch) * glideK; if (std::fabs(pitch - pitchTarget) < 1e-4) pitch = pitchTarget; }
      // modulators
      ampOut = amp.tick(dt); for (int m = 0; m < 2; m++) modOut[m] = mod[m].tick(dt);
      if (B_(kp::PAT_ON)) { patGate = pat.tick(*P, pv.data(), stepLen, cPat, dt); if (pat.strike) patternStrike(); } else patGate = 1;
      const double st = sweep.at(t);
      // the knock: phase modulation of OSC 1
      double kfac = 1;
      if (click.on && click.mode == C_KNOCK && click.kd > 1e-4) {
        kfac = 1 + std::sin(TAU * click.kph) * click.kd; click.kd *= click.kdk;
        const double f0 = oscFreq(0, 0); const double pm = std::exp2(st / 12);
        click.kph += P_(kp::CLICK_KRATIO) * f0 * (1 + (pm - 1) * P_(kp::CLICK_KSWEEP)) * dt; click.kph -= std::floor(click.kph);
      }
      if (click.on && click.mode == C_BURST) burstGain(t);
      // sources into the three buses
      double bus[3][2] = {{0, 0}, {0, 0}, {0, 0}}; double sub = 0;
      for (int o = 0; o < 2; o++) {
        if (!osc[o].on) continue;
        double l, r; oscFrame(o, st, kfac, &l, &r, sub);
        const int rt = I_(kp::osc(o, kp::OSC1_ROUTE)); const double pn = P_(kp::osc(o, kp::OSC1_PAN));
        if (nch == 2 && pn != 0 && rt != R_RES) { double gl, gr; panGains(pn, gl, gr); l *= gl; r *= gr; }
        bus[rt][0] += l; bus[rt][1] += r;
      }
      for (int k = 0; k < 2; k++) {
        if (!noise[k].on) continue;
        const double x = noiseFrame(k); const int b = kp::noise(k, kp::NOISE1_ON) - kp::NOISE1_ON;
        const int rt = I_(b + kp::NOISE1_ROUTE); const double pn = P_(b + kp::NOISE1_PAN);
        if (nch == 2 && pn != 0 && rt != R_RES) { double gl, gr; panGains(pn, gl, gr); bus[rt][0] += x * gl; bus[rt][1] += x * gr; }
        else { bus[rt][0] += x; bus[rt][1] += x; }
      }
      if (click.on && click.mode <= C_MALLET) {
        const double x = clickFrame(); const int rt = I_(kp::CLICK_ROUTE); const double pn = P_(kp::CLICK_PAN);
        if (nch == 2 && pn != 0 && rt != R_RES) { double gl, gr; panGains(pn, gl, gr); bus[rt][0] += x * gl; bus[rt][1] += x * gr; }
        else { bus[rt][0] += x; bus[rt][1] += x; }
      }
      // resonator (mono), with the loop's return
      double y[2];
      if (res.on) {
        const double x = (nch == 2 ? (bus[R_RES][0] + bus[R_RES][1]) * 0.5 : bus[R_RES][0]);
        const double r = resFrame(x, resFreq(), lOn ? lPrev * lAmt : 0);
        const double dry = P_(kp::RES_DRY);
        y[0] = r + bus[R_RES][0] * dry + bus[R_FILTER][0]; y[1] = r + bus[R_RES][1] * dry + bus[R_FILTER][1];
      } else { y[0] = bus[R_RES][0] + bus[R_FILTER][0] + (lOn ? lPrev * lAmt : 0); y[1] = bus[R_RES][1] + bus[R_FILTER][1] + (lOn ? lPrev * lAmt : 0); }
      // the low-pass gate's vactrol follows the amp envelope
      double lpg = 1;
      if (fOn && fType == F_LPG) {
        const double tg = ampOut * velG * lpgIn; lpgV += (tg - lpgV) * (tg > lpgV ? lpgA : lpgR);
        if ((lpgCtr++ & 3) == 0) fg = svfG(30 + (cut - 30) * std::pow(clampv(lpgV, 0.0, 1.2), 1.7), sr);
        lpg = std::pow(clampv(lpgV, 0.0, 1.2), 1.4);
      }
      // filter, drive, eq per channel
      double ampG = (fOn && fType == F_LPG ? levelG : ampOut * gain) * patGate;
      for (int c = 0; c < nch; c++) {
        Chan& C = ch[c]; double v = y[c];
        if (dOn && dPos == 1) v = drive(v, C);
        if (fOn) v = filter(v, C, lpg);
        if (dOn && dPos == 0) v = drive(v, C);
        if (eqOn) v = eq(v, C);
        if (c == 0 && lOn) { double fb = lHP.run(v * 1.3); C.loopLP += (1 - std::exp(-TAU * 6500 * dt)) * (fb - C.loopLP); lPrev = lBP.run(C.loopLP); }
        v += bus[R_AMP][c] + sub;
        v *= ampG * (click.on && click.mode == C_BURST ? click.burst[c] : 1) * (lOn ? lDipNow : 1);
        frameL[c] = v;
      }
      if (nch == 1) frameL[1] = frameL[0];
      // out: pan, width, dry and sends
      const double pan = clampv(P_(kp::OUT_PAN) + pan0 + pat.pan, -1.0, 1.0);
      double L, R;
      if (nch == 1) { double gl, gr; panGains(pan, gl, gr); L = frameL[0] * gl; R = frameL[0] * gr; }
      else {
        const double w = P_(kp::OUT_WIDTH), m = (frameL[0] + frameL[1]) * 0.5, s = (frameL[0] - frameL[1]) * 0.5 * w;
        L = (m + s) * std::min(1.0, 1 - pan); R = (m - s) * std::min(1.0, 1 + pan);
      }
      const double dry = P_(kp::OUT_DRY), chr = P_(kp::OUT_CHAR), ech = P_(kp::OUT_ECHO), spc = P_(kp::OUT_SPACE), spr = P_(kp::OUT_SPRING);
      const int j = off + i;
      if (duck == DK_DUCKED && out.duck) { L *= out.duck[j]; R *= out.duck[j]; }
      float* const* to = B_(kp::OUT_BUS) ? out.bus : out.dry;   // through the drum bus, or straight to the mix
      to[0][j] += (float)(L * dry * (1 - chr)); to[1][j] += (float)(R * dry * (1 - chr));
      if (chr > 0) { out.chr[0][j] += (float)(L * chr); out.chr[1][j] += (float)(R * chr); }
      if (ech > 0) { out.echo[0][j] += (float)(L * ech); out.echo[1][j] += (float)(R * ech); }
      if (spc > 0) { out.space[0][j] += (float)(L * spc); out.space[1][j] += (float)(R * spc); }
      if (spr > 0) { out.spring[0][j] += (float)(L * spr); out.spring[1][j] += (float)(R * spr); }
      // time, gate length, the end of the voice
      t += dt; gateT += dt;
      if (gate && I_(kp::PLAY_TRIGGER) == TR_ONESHOT && gateT >= P_(kp::PLAY_LENGTH) && I_(kp::PLAY_MODE) != PM_DRONE) release();
      const double a = std::fabs(L) + std::fabs(R);
      if (a < 2e-6) silentT += dt; else silentT = 0;
      const bool lpgRings = fOn && fType == F_LPG && lpgV > 1e-5 && !killing;
      if ((amp.idle() && !lpgRings) || (!gate && silentT > 0.3)) { active = false; prog.reset(); hold.reset(); return false; }
    }
    return true;
  }
  void controlStep(const Shared& S) {
    control(S);
    if (rebind) { rebind = false; rebindSamples(); }
    if (nch == 1 && stereoNeeded()) { ch[1] = ch[0]; nch = 2; }   // (a pan or a spread turned up while it sounds)
    // keep the sources' and the click's parameters current
    for (int o = 0; o < 2; o++) if (osc[o].on) {
      Osc& O = osc[o]; const int b = kp::osc(o, kp::OSC1_ON) - kp::OSC1_ON; O.env.params(pv.data(), b + kp::OSC1_DELAY, sr);
      // the unison count turned while the note sounds: the voices added start where the first one is (a sample's at
      // its place, a wave's at a phase of their own)
      const int n = std::max(1, std::min(8, I_(b + kp::OSC1_UNISON)));
      if (n != O.n && (O.mode == OSC_DCO || O.mode == OSC_WAVE || O.mode == OSC_FM || (O.mode == OSC_SAMPLE && !B_(b + kp::OSC1_GRAIN)))) {
        for (int k = O.n; k < n; k++) {
          O.ph[k] = std::fmod(O.ph[0] + 0.618034 * k, 1.0); O.drift[k] = 0; O.fb[k] = 0; O.fy1[k] = O.fy2[k] = 0;
          O.spos[k] = O.spos[0]; O.sdone[k] = O.sdone[0];
        }
        O.n = n;
      }
      if (O.n > 1) unison(O, b);
      if (O.mode == OSC_PARTIALS) {
        const int np = std::min(48, I_(b + kp::OSC1_PARTS)); const double sl = P_(b + kp::OSC1_SLOPE), pd = P_(b + kp::OSC1_PDECAY), ds = P_(b + kp::OSC1_DSLOPE);
        for (int k = 0; k < np; k++) { O.pa[k] = std::pow(k + 1.0, -sl); O.pk[k] = t60coef(pd / std::pow(k + 1.0, ds), sr); }
      }
    }
    for (int k = 0; k < 2; k++) if (noise[k].on) { const int b = kp::noise(k, kp::NOISE1_ON) - kp::NOISE1_ON; noise[k].env.params(pv.data(), b + kp::NOISE1_DELAY, sr); noise[k].type = I_(b + kp::NOISE1_TYPE); }
    if (res.on && res.mode == RM_COMB) {
      res.coef = 1 - std::exp(-TAU * std::min((double)P_(kp::RES_LOOPF), sr * 0.45) * dt);
      for (auto& b : res.lpf) { b.lp(std::min((double)P_(kp::RES_LOOPF), sr * 0.45), 0.7071, sr); }
    }
    if (res.on && res.mode == RM_MODAL) {
      res.peK = std::exp(-dt / std::max(1e-3, (double)P_(kp::RES_BENDT)));
      modalLaws(); modalCoefs(resFreq() * std::exp2(P_(kp::RES_BEND) * res.pe));
    }
  }
};

}  // namespace kr
