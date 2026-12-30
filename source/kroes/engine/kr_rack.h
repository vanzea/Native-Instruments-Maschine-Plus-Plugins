// KROES - the rack: one per instance. Voices send into ECHO (the GDT-1 tape dub, or the page's ping-pong lead echo),
// SPACE (a convolution space - hall, industrial, room, spring - or the Rumble Rack Swells FDN), SPRING (the GDT-1
// spring, which most of the drums lean on) and CHARACTER (the Dark Tech drive chain); everything leaves through the
// page's MASTER (high-pass, shelves, glue compressor with transformer drive, darkness low-pass, crush, limiter, clip),
// with the FLOOR (crackle, hiss, field) underneath. A stage whose input has been quiet for longer than its tail
// stops computing.
#pragma once
#include "kr_print.h"

namespace kr {

// ---------------------------------------------------------------- partitioned convolution (uniform, overlap-save)
// latency: one block (B frames); input blocks that were silent are skipped in the spectral sum. The kernel (the
// IR's partition spectra) is made with the program, off the audio thread; the convolver is the running state.
struct Convolver {
  static constexpr int B = 512, N = 2 * B, BINS = B + 1;
  std::shared_ptr<const ConvKernel> K; FFT fft; int P = 0, irCh = 0, inCh = 1; size_t irLen = 0;
  std::vector<float> Xre[2], Xim[2]; std::vector<char> nz[2];
  std::vector<double> in[2], out[2];
  std::vector<cd> work; std::vector<float> aRe, aIm;
  int ring = 0, fill = 0; double quiet = 1e12;
  Convolver(std::shared_ptr<const ConvKernel> k, int inputs) : K(std::move(k)), inCh(inputs) {
    fft.init(N); work.resize(N); aRe.assign(BINS, 0.f); aIm.assign(BINS, 0.f);
    for (int c = 0; c < 2; c++) { in[c].assign(N, 0.0); out[c].assign(B, 0.0); }
    if (K) { P = K->P; irCh = K->irCh; irLen = K->irLen; for (int c = 0; c < 2; c++) { Xre[c].assign((size_t)P * BINS, 0.f); Xim[c].assign((size_t)P * BINS, 0.f); nz[c].assign((size_t)P, 0); } }
  }
  bool active() const { return P > 0 && quiet < (double)irLen + 2 * B; }
  // add the wet signal of n frames into oL/oR; inL/inR: the input (summed to mono for a mono convolver)
  void process(const float* inL, const float* inR, float* oL, float* oR, int n) {
    if (P == 0) return;
    for (int i = 0; i < n; i++) {
      const double xl = inCh == 1 ? (inL[i] + inR[i]) * 0.5 : inL[i], xr = inCh == 1 ? xl : inR[i];
      if (xl != 0 || xr != 0) quiet = 0; else quiet += 1;
      in[0][(size_t)(B + fill)] = xl; in[1][(size_t)(B + fill)] = xr;
      oL[i] += (float)out[0][(size_t)fill]; oR[i] += (float)out[1][(size_t)fill];
      if (++fill == B) { block(); fill = 0; }
    }
  }
  static void mac(float* __restrict ar, float* __restrict ai, const float* __restrict xr, const float* __restrict xi, const float* __restrict hr, const float* __restrict hi, int n) {
    for (int k = 0; k < n; k++) { ar[k] += xr[k] * hr[k] - xi[k] * hi[k]; ai[k] += xr[k] * hi[k] + xi[k] * hr[k]; }
  }
  void block() {
    const bool skip = quiet > (double)irLen + 2 * B;
    const int chans = inCh == 1 ? 1 : 2;
    for (int c = 0; c < chans; c++) {
      bool any = false; for (int i = 0; i < N; i++) if (in[c][(size_t)i] != 0) { any = true; break; }
      nz[c][(size_t)ring] = (char)any;
      if (any) {
        for (int i = 0; i < N; i++) work[(size_t)i] = cd(in[c][(size_t)i], 0.0);
        fft.run(work.data(), false);
        float* xr = &Xre[c][(size_t)ring * BINS]; float* xi = &Xim[c][(size_t)ring * BINS];
        for (int k = 0; k < BINS; k++) { xr[k] = (float)work[(size_t)k].real(); xi[k] = (float)work[(size_t)k].imag(); }
      }
      for (int i = 0; i < B; i++) in[c][(size_t)i] = in[c][(size_t)(i + B)];
    }
    // the outputs: one per IR channel for a mono input, one per input channel otherwise
    for (int o = 0; o < 2; o++) {
      const int xc = inCh == 1 ? 0 : o, hc = std::min(o, irCh - 1);
      if (skip) { std::fill(out[o].begin(), out[o].end(), 0.0); continue; }
      std::fill(aRe.begin(), aRe.end(), 0.f); std::fill(aIm.begin(), aIm.end(), 0.f);
      bool used = false;
      for (int p = 0; p < P; p++) {
        const int slot = (ring - p + P) % P;
        if (!nz[xc][(size_t)slot]) continue;
        used = true;
        mac(aRe.data(), aIm.data(), &Xre[xc][(size_t)slot * BINS], &Xim[xc][(size_t)slot * BINS], &K->re[hc][(size_t)p * BINS], &K->im[hc][(size_t)p * BINS], BINS);
      }
      if (!used) { std::fill(out[o].begin(), out[o].end(), 0.0); continue; }
      for (int k = 0; k < BINS; k++) work[(size_t)k] = cd(aRe[(size_t)k], aIm[(size_t)k]);
      for (int k = BINS; k < N; k++) work[(size_t)k] = std::conj(work[(size_t)(N - k)]);
      fft.run(work.data(), true);
      for (int i = 0; i < B; i++) out[o][(size_t)i] = work[(size_t)(B + i)].real();
    }
    ring = (ring + 1) % P;
  }
};

// ---------------------------------------------------------------- the Rumble Rack Swells FDN
struct Swells {
  static constexpr int FN = 8;
  double SR = 48000; std::vector<Delay> lines; double lpz[FN] = {}, hpz[FN] = {}, s[FN] = {}, rd[FN] = {};
  std::vector<Allpass> apL, apR; Delay pre; double lfo[FN] = {0, 1.3, 2.6, 3.9, 0.7, 2.1, 4.4, 5.2}; double gr = 1, tL = 0, tR = 0; DCBlock dcl, dcr; double quiet = 1e12;
  void prepare(double sr) {
    SR = sr; static const double BASE[FN] = {1123, 1289, 1531, 1811, 2003, 2273, 2531, 2801};
    const double sc = SR / 48000; lines.assign(FN, Delay());
    for (int i = 0; i < FN; i++) lines[(size_t)i].init((int)std::ceil(BASE[i] * sc * 3.2) + 64);
    apL.clear(); apR.clear();
    for (double v : {142, 107, 379, 277, 191, 89}) { Allpass a; a.init((int)std::ceil(v * sc), 0.72); apL.push_back(a); }
    for (double v : {151, 113, 397, 293, 181, 97}) { Allpass a; a.init((int)std::ceil(v * sc), 0.72); apR.push_back(a); }
    pre.init((int)std::ceil(sr * 0.35) + 8);
  }
  bool active() const { return quiet < SR * 25; }
  void process(const float* inL, const float* inR, float* oL, float* oR, int n, double decay, double size, double damp, double eq, double preS, double level) {
    static const double BASE[FN] = {1123, 1289, 1531, 1811, 2003, 2273, 2531, 2801};
    double ein = 0; for (int i = 0; i < n; i++) ein += std::fabs(inL[i]) + std::fabs(inR[i]);
    if (ein < 1e-7) { quiet += n; if (quiet > SR * 25) return; } else quiet = 0;
    const double modD = 0.35, comp = 0.5, srsc = SR / 48000, rt = expmap(decay, 0.35, 22);
    const double aDamp = onepoleA(expmap(1 - damp, 900, 16000), SR), aHp = onepoleA(70, SR), tilt = onepoleA(700, SR);
    const double gLow = eq < 0 ? 1 : 1 - eq * 0.85, gHigh = eq > 0 ? 1 + eq * 1.4 : 1 + eq * 0.95;
    double lens[FN], gains[FN], md[FN];
    for (int i = 0; i < FN; i++) { const double L = std::max(24.0, BASE[i] * srsc * lerp(0.35, 2.6, size)); lens[i] = L; gains[i] = std::pow(10, (-3 * L) / (rt * SR)); }
    const double thr = lerp(0.5, 0.06, comp), ratio = 1 / (1 + comp * 7), mk = 1 + comp * 1.9;
    for (int k = 0; k < FN; k++) { lfo[k] += (0.11 + k * 0.037) / SR * TAU * n; if (lfo[k] > TAU) lfo[k] -= TAU; md[k] = std::min(lens[k] + std::sin(lfo[k]) * modD * 9 * srsc, (double)lines[(size_t)k].n - 4); }
    const double pd = clampv(preS * SR, 1.0, (double)pre.n - 4);
    for (int i = 0; i < n; i++) {
      pre.write((inL[i] + inR[i]) * 0.5);
      double dl = pre.read(pd), dr = dl;
      for (size_t a = 0; a < 6; a++) { dl = apL[a].run(dl); dr = apR[a].run(dr); }
      for (int k = 0; k < FN; k++) {
        double v = lines[(size_t)k].read(md[k]);
        lpz[k] = v + aDamp * (lpz[k] - v); v = lpz[k]; hpz[k] = v + aHp * (hpz[k] - v); v = v - hpz[k]; rd[k] = v; s[k] = v * gains[k];
      }
      for (int st = 1; st < FN; st <<= 1) for (int j = 0; j < FN; j += st << 1) for (int k = 0; k < st; k++) { const double a = s[j + k], b = s[j + k + st]; s[j + k] = a + b; s[j + k + st] = a - b; }
      for (int k = 0; k < FN; k++) lines[(size_t)k].write(s[k] * 0.35355339 + ((k & 1) ? dr : dl) * 0.4);
      double wl = (rd[0] + rd[2] + rd[4] + rd[6]) * 0.42, wr = (rd[1] + rd[3] + rd[5] + rd[7]) * 0.42;
      tL = wl + tilt * (tL - wl); tR = wr + tilt * (tR - wr);
      wl = tL * gLow + (wl - tL) * gHigh; wr = tR * gLow + (wr - tR) * gHigh;
      const double pk = std::max(std::fabs(wl), std::fabs(wr)), over = pk > thr ? thr + (pk - thr) * ratio : pk, g = pk > 1e-6 ? over / pk : 1;
      gr += (g - gr) * (g < gr ? 0.02 : 0.0009);
      oL[i] += (float)(dcl.run(wl * gr * mk) * level); oR[i] += (float)(dcr.run(wr * gr * mk) * level);
    }
  }
};

// ---------------------------------------------------------------- the page's master bus compressor (MasterBus)
struct Glue {
  double SR = 48000, g = 0, gF = 0, gS = 0, yl = 0, yr = 0, og = 1; SVF hl, hr; double hg = 0, ta = 0, tG = 1, fl = 0, fr = 0, sl = 0, sr = 0;
  void prepare(double s) { SR = s; hg = svfG(100, SR); ta = std::exp(-TAU * 20 / SR); const double w = TAU * 80 / SR; tG = std::sqrt(1 - 2 * ta * std::cos(w) + ta * ta) / (1 - ta); }
  // thr dB, ratio, attack/release ms, drive 0..1, output dB
  void process(float* L, float* R, int n, double thr, double ratio, double att, double rel, double drive, double outDb, bool comp) {
    const double W = 6, slope = 1 - 1 / std::max(1.0, ratio);
    const double aA = std::exp(-1 / (att * 0.001 * SR)); (void)rel;
    const double aRf = std::exp(-1 / (0.08 * SR)), aAs = std::exp(-1 / (0.4 * SR)), aRs = std::exp(-1 / (1.5 * SR));
    const double d = 0.01 + 3.5 * drive * drive; const bool dOn = drive > 0.004; const double bias = 0.06, tb = std::tanh(d * bias);
    const double ogT = std::pow(10, outDb / 20), a = ta, k1 = (1 - a) * tG;
    for (int i = 0; i < n; i++) {
      const double xl = L[i], xr = R[i];
      double grd = 0;
      if (comp) {
        hl.run(xl, hg, 1.414); hr.run(xr, hg, 1.414);
        const double pk = std::max(std::fabs(hl.hp), std::fabs(hr.hp)), lv = 20 * std::log10(pk + 1e-9), o = lv - thr;
        const double t = 2 * o < -W ? 0 : 2 * o > W ? o * slope : slope * (o + W / 2) * (o + W / 2) / (2 * W);
        gF = t > gF ? aA * gF + (1 - aA) * t : aRf * gF + (1 - aRf) * t;
        gS = t > gS ? aAs * gS + (1 - aAs) * t : aRs * gS + (1 - aRs) * t;
        g = std::max(gF, gS); grd = g;
      }
      const double gn = std::exp(-grd * 0.1151292546);
      double y1 = xl * gn, y2 = xr * gn;
      if (dOn) {
        fl = a * fl + k1 * y1; fr = a * fr + k1 * y2;
        const double s1 = (std::tanh(d * (fl + bias)) - tb) / d, s2 = (std::tanh(d * (fr + bias)) - tb) / d;
        y1 = (s1 - a * sl) / k1; y2 = (s2 - a * sr) / k1; sl = s1; sr = s2;
      }
      og += (ogT - og) * 0.002;
      L[i] = (float)(y1 * og); R[i] = (float)(y2 * og);
    }
  }
};

// a look-ahead peak limiter in the manner of the Web Audio compressor the page ends with (6 ms look-ahead, hard
// knee, ratio 20, 1 ms attack, 100 ms release, its automatic make-up gain)
struct Limiter {
  double SR = 48000; Delay dl[2]; int la = 288; double env = 0;
  // the running maximum of the last la+1 levels (a monotonic queue)
  std::vector<float> qv; std::vector<int64_t> qt; int qh = 0, qn = 0; int64_t now = 0;
  void prepare(double s) { SR = s; la = (int)std::lround(0.006 * SR); for (auto& d : dl) d.init(la + 8); qv.assign((size_t)la + 2, 0.f); qt.assign((size_t)la + 2, 0); qh = qn = 0; now = 0; env = 0; }
  void process(float* L, float* R, int n, double thrDb) {
    const double ratio = 20, aA = std::exp(-1 / (0.001 * SR)), aR = std::exp(-1 / (0.1 * SR));
    const double outFull = thrDb + (0 - thrDb) / ratio, makeup = std::pow(std::pow(10, -outFull / 20), 0.6);
    const double thrLin = std::pow(10, thrDb / 20); const int cap = (int)qv.size();
    for (int i = 0; i < n; i++) {
      const float x = std::max(std::fabs(L[i]), std::fabs(R[i]));
      while (qn > 0 && qv[(size_t)((qh + qn - 1) % cap)] <= x) qn--;
      qv[(size_t)((qh + qn) % cap)] = x; qt[(size_t)((qh + qn) % cap)] = now; qn++;
      while (qt[(size_t)qh] <= now - la - 1) { qh = (qh + 1) % cap; qn--; }
      const double m = qv[(size_t)qh]; now++;
      double red = 0; if (m > thrLin) red = 20 * std::log10(m / thrLin) * (1 - 1 / ratio);
      env = red > env ? aA * env + (1 - aA) * red : aR * env + (1 - aR) * red;
      const double g = (env > 1e-6 ? std::exp(-env * 0.1151292546497023) : 1) * makeup;
      dl[0].write(L[i]); dl[1].write(R[i]);
      L[i] = (float)(dl[0].read(la) * g); R[i] = (float)(dl[1].read(la) * g);
    }
  }
};

// ---------------------------------------------------------------- the rack
struct Rack {
  double sr = 48000, bpm = 120; int maxBlock = 512; int64_t clock = 0;
  // stage inputs (the voices write into these) and work buffers
  std::vector<float> echoIn[2], spaceIn[2], springIn[2], chrIn[2], ensIn[2], busIn[2], tmp[2], wet[2];
  // the drum bus: a biased tanh in parallel with the dry signal (the page's drum-bus distortion)
  Biquad buLp[2], buDc[2], buHp[2]; double buQuiet = 1e12, buTone = -1, buHpF = -1;
  // ensemble
  Delay ensD; double ensPh = 0;
  // echo: tape (two cross-coupled delays) and ping-pong
  Delay ta, tb, pL, pR, eA, eB, rvPre; Biquad tIn, tHpA, tLpA, tHpB, tLpB, tRet[2], pHp, pPre, pLpA, pHpB, pLpB, rvHp;
  double wowPh = 0, flPh = 0, wobPh = 0, eaPh = 0, ebPh = 0, echoQuiet = 1e12; double wc = 1, ws = 0, fc_ = 1, fs_ = 0;
  // spaces, character, master
  std::shared_ptr<Convolver> space, spring; Swells fdn; Biquad spHp[2], spLp[2], sprHp[2];
  Biquad chLp[2]; double chrQuiet = 1e12;
  Biquad mHp[2], mLo[2], mHi[2], mLp[2]; Glue glue; Limiter lim; double crushV[2] = {}; int crushN = 0;
  // floor
  BufferPtr crackle, hiss, field; size_t flPos = 0; Biquad crLp[2], fiLp;

  void prepare(double sampleRate, int block) {
    sr = sampleRate; maxBlock = block;
    for (int c = 0; c < 2; c++) for (auto* v : {&echoIn[c], &spaceIn[c], &springIn[c], &chrIn[c], &ensIn[c], &busIn[c], &tmp[c], &wet[c]}) v->assign((size_t)block, 0.f);
    for (auto& b : buDc) b.hp(12, std::pow(10, 0.5 / 20), sr);
    buTone = buHpF = -1; buQuiet = 1e12;
    ensD.init((int)(0.06 * sr) + 8);
    for (auto* d : {&ta, &tb, &pL, &pR}) d->init((int)(4.2 * sr) + 8);
    eA.init((int)(0.05 * sr)); eB.init((int)(0.05 * sr)); rvPre.init((int)(0.05 * sr));
    fdn.prepare(sr); glue.prepare(sr); lim.prepare(sr);
    // the floor's loops (seeded: every instance the same)
    { Mulberry r(0xC0FFEE); auto b = makeBuffer(2, (size_t)(3 * sr), sr);
      for (int ch = 0; ch < 2; ch++) { float* d = b->ch[ch].data(); const size_t n = b->size();
        for (size_t i = 0; i < n; i++) { d[i] = (float)((r() * 2 - 1) * 0.012); if (r() < 0.00045) { const double a = std::pow(r(), 2.2) * 0.85; const int len = 2 + (int)std::floor(r() * 20); for (int j = 0; j < len && i + (size_t)j < n; j++) d[i + (size_t)j] = (float)(d[i + (size_t)j] + a * (1 - (double)j / len) * (r() * 2 - 1)); } } }
      crackle = b; }
    { Mulberry r(0xF1E1D); auto b = makeBuffer(1, (size_t)(3 * sr), sr); double v = 0; for (auto& x : b->ch[0]) { v = (v + (r() * 2 - 1) * 0.02) * 0.996; x = (float)(v * 1.4); } field = b; }
    { Mulberry r(0x4155); auto b = makeBuffer(1, (size_t)(2 * sr), sr); double l = 0; for (auto& x : b->ch[0]) { const double w = r() * 2 - 1; l += 0.05 * (w - l); x = (float)(l * 2.2); } hiss = b; }
    for (auto& b : crLp) b.lp(7200, std::pow(10, 0.5 / 20), sr); fiLp.lp(760, std::pow(10, 0.5 / 20), sr);
  }
  void clear(int n) { for (int c = 0; c < 2; c++) for (auto* v : {&echoIn[c], &spaceIn[c], &springIn[c], &chrIn[c], &ensIn[c], &busIn[c]}) std::fill(v->begin(), v->begin() + n, 0.f); }

  static double sat(double x, double g) { return g < 0.01 ? x : std::tanh(g * x) / g; }

  // process n frames: the voices' dry mix is in L/R, the stage inputs in the buffers above; v: the rack's parameters
  void process(float* L, float* R, int n, const float* v, bool ensembleOnDry) {
    // ---- the drum bus: dry (1 - x) plus a tanh of the boosted, biased signal (low-passed, DC-blocked; 0.75 x), then a
    // high-pass on the sum. The bias makes the tanh lopsided: each hit gets even harmonics and a low thump under it.
    double bin = 0; for (int i = 0; i < n; i++) bin += std::fabs(busIn[0][(size_t)i]) + std::fabs(busIn[1][(size_t)i]);
    if (bin > 0) buQuiet = 0; else buQuiet += n;
    if (buQuiet < sr * 0.5) {
      const double x = v[kp::BUS_AMT], dryG = 1 - x, wetG = 0.75 * x, pre = 0.25 + 2.2 * x, bias = v[kp::BUS_BIAS], dc0 = std::tanh(4 * bias);
      if (v[kp::BUS_TONE] != buTone) { buTone = v[kp::BUS_TONE]; for (auto& b : buLp) b.lp(buTone, std::pow(10, 0.5 / 20), sr); }
      if (v[kp::BUS_HP] != buHpF) { buHpF = v[kp::BUS_HP]; for (auto& b : buHp) b.hp(buHpF, std::pow(10, 0.7 / 20), sr); }
      for (int c = 0; c < 2; c++) {
        float* o = c ? R : L; const float* s = busIn[c].data();
        for (int i = 0; i < n; i++) {
          const double u = clampv(pre * s[i] + bias, -1.0, 1.0);
          const double w = buDc[c].run(buLp[c].run(std::tanh(4 * u) - dc0));
          o[i] += (float)buHp[c].run(dryG * s[i] + wetG * w);
        }
      }
    }
    // ---- ensemble (an insert on the voices' sum, before the sends when the patch is not a kit)
    const double eAmt = v[kp::ENS_AMT];
    if (eAmt > 0.001 && ensembleOnDry) {
      const double T = v[kp::ENS_TIME] * sr, dep = v[kp::ENS_DEPTH], rate = v[kp::ENS_RATE], spr = v[kp::ENS_SPREAD];
      double gl1, gr1, gl2, gr2; panGains(-spr, gl1, gr1); panGains(spr, gl2, gr2);
      const double dry = 1 - 0.38 * eAmt, wetG = 0.42 * eAmt;
      for (int i = 0; i < n; i++) {
        const double x = (L[i] + R[i]) * 0.5; ensD.write(x);
        ensPh += rate / sr; if (ensPh >= 1) ensPh -= 1;
        const double m = std::sin(TAU * ensPh) * dep;
        const double a = ensD.read(std::max(1.0, T * (1 + m))), b = ensD.read(std::max(1.0, T * (1 - m)));
        L[i] = (float)(L[i] * dry + (a * gl1 + b * gl2) * wetG); R[i] = (float)(R[i] * dry + (a * gr1 + b * gr2) * wetG);
      }
    }
    for (int c = 0; c < 2; c++) std::fill(wet[c].begin(), wet[c].begin() + n, 0.f);
    // ---- character (the Dark Tech chain): into the dry mix, the space and the echo
    double cin = 0; for (int i = 0; i < n; i++) cin += std::fabs(chrIn[0][(size_t)i]) + std::fabs(chrIn[1][(size_t)i]);
    if (cin > 0) chrQuiet = 0; else chrQuiet += n;
    if (chrQuiet < sr * 0.5) {
      const double d1 = 1 + v[kp::CHAR_DRIVE] * 2.2, d2 = 1 + v[kp::CHAR_DRIVE] * 1.1, gin = v[kp::CHAR_IN], lvl = v[kp::CHAR_LEVEL];
      const double toSpace = v[kp::CHAR_SPACE], toEcho = v[kp::CHAR_ECHO];
      for (int c = 0; c < 2; c++) chLp[c].lp(v[kp::CHAR_TONE], std::pow(10, 0.8 / 20), sr);
      for (int i = 0; i < n; i++) for (int c = 0; c < 2; c++) {
        double x = chLp[c].run(chrIn[c][(size_t)i] * gin);
        x = ntanh(ntanh(x, d1), d2) * lvl;
        (c ? R : L)[i] += (float)x;
        spaceIn[c][(size_t)i] += (float)(x * toSpace); echoIn[c][(size_t)i] += (float)(x * toEcho);
      }
    }
    // ---- echo
    double ein = 0; for (int i = 0; i < n; i++) ein += std::fabs(echoIn[0][(size_t)i]) + std::fabs(echoIn[1][(size_t)i]);
    if (ein > 0) echoQuiet = 0; else echoQuiet += n;
    const double fbE = v[kp::ECHO_FB];
    const double echoTail = sr * (fbE < 0.99 ? 0.5 + 12 * (v[kp::ECHO_SYNC] > 0.5 ? v[kp::ECHO_BEATS] * 60 / bpm : v[kp::ECHO_MS]) / std::max(0.05, -std::log10(std::max(0.01, fbE))) : 60);
    if (echoQuiet < echoTail) {
      const double T = std::max(0.002, (double)(v[kp::ECHO_SYNC] > 0.5 ? v[kp::ECHO_BEATS] * 60 / bpm : v[kp::ECHO_MS]));
      const double toSpace = v[kp::ECHO_SPACE], ret = v[kp::ECHO_RET], sg = v[kp::ECHO_SAT] * 4.8;
      if ((int)v[kp::ECHO_MODE] == E_TAPE) {
        tIn.hp(110, std::pow(10, 0.7 / 20), sr);
        for (auto* b : {&tHpA, &tHpB}) b->hp(v[kp::ECHO_HP], std::pow(10, 0.7 / 20), sr);
        for (auto* b : {&tLpA, &tLpB}) b->lp(v[kp::ECHO_LP], std::pow(10, 0.7 / 20), sr);
        for (auto& b : tRet) b.lp(v[kp::ECHO_TONE], std::pow(10, 0.6 / 20), sr);
        double gl, gr; panGains(-0.85, gl, gr); double hl, hr; panGains(0.85, hl, hr);
        const double wow = v[kp::ECHO_WOW] * 0.01, fl = v[kp::ECHO_FLUTTER] * 0.001;
        const double wr = std::cos(TAU * 0.42 / sr), wi = std::sin(TAU * 0.42 / sr), fr = std::cos(TAU * 6.8 / sr), fi = std::sin(TAU * 6.8 / sr);
        { const double m = 1 / std::sqrt(wc * wc + ws * ws); wc *= m; ws *= m; const double q = 1 / std::sqrt(fc_ * fc_ + fs_ * fs_); fc_ *= q; fs_ *= q; }
        for (int i = 0; i < n; i++) {
          { const double a = wc * wr - ws * wi; ws = wc * wi + ws * wr; wc = a; const double b = fc_ * fr - fs_ * fi; fs_ = fc_ * fi + fs_ * fr; fc_ = b; }
          const double d = (T + wow * ws + fl * fs_) * sr;
          const double x = tIn.run((echoIn[0][(size_t)i] + echoIn[1][(size_t)i]) * 0.5);
          const double oa = ta.read(std::max(1.0, d)), ob = tb.read(std::max(1.0, d));
          const double pa = sat(tLpA.run(tHpA.run(oa)), sg), pb = sat(tLpB.run(tHpB.run(ob)), sg);
          ta.write(x + pb * fbE); tb.write(pa * fbE);
          const double l = tRet[0].run(pa * gl + pb * hl), r = tRet[1].run(pa * gr + pb * hr);
          L[i] += (float)(l * ret); R[i] += (float)(r * ret);
          spaceIn[0][(size_t)i] += (float)(l * toSpace); spaceIn[1][(size_t)i] += (float)(r * toSpace);
        }
      } else {   // ping-pong (the page's lead effects): low-pass one way, high-pass and saturation the other, an ensemble
        pHp.hp(240, std::pow(10, 0.6 / 20), sr); pPre.lp(std::min(16000.0, v[kp::ECHO_LP] * 1.3), std::pow(10, 0.5 / 20), sr);
        pLpA.lp(v[kp::ECHO_LP], std::pow(10, 0.6 / 20), sr); pLpB.lp(v[kp::ECHO_LP], std::pow(10, 0.6 / 20), sr); pHpB.hp(v[kp::ECHO_HP], std::pow(10, 0.6 / 20), sr);
        rvHp.hp(500, std::pow(10, 0.7 / 20), sr);
        // the returns and the ensemble's taps go through stereo panners (equal power, 0.707 in the centre)
        double gl, gr; panGains(-0.8, gl, gr); double hl, hr; panGains(0.8, hl, hr); gl *= 0.7071; gr *= 0.7071; hl *= 0.7071; hr *= 0.7071;
        double al, ar, bl, br; panGains(-0.85, al, ar); panGains(0.85, bl, br); al *= 0.7071; ar *= 0.7071; bl *= 0.7071; br *= 0.7071;
        const double ens = v[kp::ECHO_ENS] * 0.45, wob = v[kp::ECHO_WOW] * 0.0023;
        for (int i = 0; i < n; i++) {
          const double x = pHp.run((echoIn[0][(size_t)i] + echoIn[1][(size_t)i]) * 0.5);
          wobPh += 0.29 / sr; if (wobPh >= 1) wobPh -= 1; eaPh += 0.37 / sr; if (eaPh >= 1) eaPh -= 1; ebPh += 0.53 / sr; if (ebPh >= 1) ebPh -= 1;
          const double d = (T + wob * std::sin(TAU * wobPh)) * sr;
          const double oL = pL.read(std::max(1.0, d)), oR = pR.read(std::max(1.0, d));
          pL.write(pPre.run(x) + sat(pLpB.run(pHpB.run(oR)), sg) * fbE); pR.write(pLpA.run(oL) * fbE);
          eA.write(x); eB.write(x);
          const double a = eA.read((0.011 + 0.0025 * std::sin(TAU * eaPh)) * sr), b = eB.read((0.017 + 0.003 * std::sin(TAU * ebPh)) * sr);
          L[i] += (float)((oL * gl + oR * hl) * ret + (a * al + b * bl) * ens);
          R[i] += (float)((oL * gr + oR * hr) * ret + (a * ar + b * br) * ens);
          rvPre.write(x); const double rv = rvHp.run(rvPre.read(0.028 * sr)) * toSpace;
          spaceIn[0][(size_t)i] += (float)rv; spaceIn[1][(size_t)i] += (float)rv;
        }
      }
    }
    // ---- space
    const int sm = (int)v[kp::SPACE_MODE];
    if (sm == SP_FDN) {
      if (fdn.active() || hasSignal(spaceIn, n)) {
        for (int c = 0; c < 2; c++) std::fill(tmp[c].begin(), tmp[c].begin() + n, 0.f);
        fdn.process(spaceIn[0].data(), spaceIn[1].data(), tmp[0].data(), tmp[1].data(), n, v[kp::SPACE_DECAY], std::max(0.05f, v[kp::SPACE_SIZE]), v[kp::SPACE_DAMP], v[kp::SPACE_EQ], v[kp::SPACE_PRE], 1);
        returnSpace(L, R, n, v, spHp, spLp, v[kp::SPACE_HP], v[kp::SPACE_LP], v[kp::SPACE_RET]);
      }
    } else if (space && (space->active() || hasSignal(spaceIn, n))) {
      for (int c = 0; c < 2; c++) std::fill(tmp[c].begin(), tmp[c].begin() + n, 0.f);
      space->process(spaceIn[0].data(), spaceIn[1].data(), tmp[0].data(), tmp[1].data(), n);
      returnSpace(L, R, n, v, spHp, spLp, v[kp::SPACE_HP], v[kp::SPACE_LP], v[kp::SPACE_RET]);
    }
    // ---- spring
    if (spring && (spring->active() || hasSignal(springIn, n))) {
      for (int c = 0; c < 2; c++) std::fill(tmp[c].begin(), tmp[c].begin() + n, 0.f);
      spring->process(springIn[0].data(), springIn[1].data(), tmp[0].data(), tmp[1].data(), n);
      returnSpace(L, R, n, v, sprHp, nullptr, v[kp::SPRING_HP], 20000, v[kp::SPRING_RET]);
    }
    // ---- floor
    const double fc = v[kp::FLOOR_CRACKLE], fh = v[kp::FLOOR_HISS], ff = v[kp::FLOOR_FIELD];
    if (fc > 0 || fh > 0 || ff > 0) {
      for (int i = 0; i < n; i++) {
        const size_t p = flPos % crackle->size(), ph = flPos % hiss->size(), pf = flPos % field->size(); flPos++;
        const double cl = crLp[0].run(crackle->at(0, p)) * fc * 0.05, cr = crLp[1].run(crackle->at(1, p)) * fc * 0.05;
        const double h = hiss->at(0, ph) * fh * 0.0017782794, f = fiLp.run(field->at(0, pf)) * ff * 0.16;
        L[i] += (float)(cl + h + f); R[i] += (float)(cr + h + f);
      }
    }
    // ---- master
    master(L, R, n, v);
    clock += n;
  }
  static bool hasSignal(const std::vector<float>* b, int n) { for (int c = 0; c < 2; c++) for (int i = 0; i < n; i++) if (b[c][(size_t)i] != 0) return true; return false; }
  void returnSpace(float* L, float* R, int n, const float* v, Biquad* hp, Biquad* lp, double hpf, double lpf, double ret) {
    (void)v;
    const bool h = hpf > 10.5, l = lp && lpf < 19900;
    for (int c = 0; c < 2; c++) { if (h) hp[c].hp(hpf, std::pow(10, 0.7 / 20), sr); if (l) lp[c].lp(lpf, std::pow(10, 0.6 / 20), sr); }
    for (int i = 0; i < n; i++) {
      double a = tmp[0][(size_t)i], b = tmp[1][(size_t)i];
      if (h) { a = hp[0].run(a); b = hp[1].run(b); }
      if (l) { a = lp[0].run(a); b = lp[1].run(b); }
      L[i] += (float)(a * ret); R[i] += (float)(b * ret);
    }
  }
  void master(float* L, float* R, int n, const float* v) {
    const double vol = dbtoa(v[kp::MASTER_VOL]);
    if (v[kp::MASTER_ON] < 0.5f) {   // (through the limiter's delay all the same: the latency stays the same)
      for (int i = 0; i < n; i++) { lim.dl[0].write(L[i]); lim.dl[1].write(R[i]); L[i] = (float)(lim.dl[0].read(lim.la) * vol); R[i] = (float)(lim.dl[1].read(lim.la) * vol); }
      return;
    }
    for (int c = 0; c < 2; c++) {
      mHp[c].hp(v[kp::MASTER_HP], std::pow(10, 0.7 / 20), sr);
      mLo[c].shelf(60, v[kp::MASTER_LOW], false, sr); mHi[c].shelf(12000, v[kp::MASTER_HIGH], true, sr);
      mLp[c].lp(v[kp::MASTER_LP], std::pow(10, 0.5 / 20), sr);
    }
    for (int i = 0; i < n; i++) {
      L[i] = (float)mHi[0].run(mLo[0].run(mHp[0].run(L[i] * 0.8)));
      R[i] = (float)mHi[1].run(mLo[1].run(mHp[1].run(R[i] * 0.8)));
    }
    const double glue_ = v[kp::MASTER_GLUE];
    glue.process(L, R, n, -6 - 40 * glue_, 2, 10, 250, v[kp::MASTER_DRIVE], 3, glue_ > 0.001);
    const double crush = v[kp::MASTER_CRUSH];
    for (int i = 0; i < n; i++) {
      double l = mLp[0].run(L[i]), r = mLp[1].run(R[i]);
      if (crush > 0.001) { const double ql = std::floor(l * 9 + 0.5) / 9, qr = std::floor(r * 9 + 0.5) / 9; l = l * (1 - crush) + ql * crush * 0.9; r = r * (1 - crush) + qr * crush * 0.9; }
      L[i] = (float)(l * 1.15); R[i] = (float)(r * 1.15);
    }
    lim.process(L, R, n, v[kp::MASTER_CEIL]);
    const double tn = std::tanh(1.25);
    for (int i = 0; i < n; i++) {
      const double l = clampv((double)L[i], -1.0, 1.0), r = clampv((double)R[i], -1.0, 1.0);
      L[i] = (float)(std::tanh(1.25 * l) / tn * 0.85 * vol); R[i] = (float)(std::tanh(1.25 * r) / tn * 0.85 * vol);
    }
  }
};

}  // namespace kr
