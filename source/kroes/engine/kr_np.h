// KROES - the twenty Noise Plethora programs (re-implementations after the module's banks A-F), each steered by X and
// Y: the Program mode of an oscillator. Ported from the SMELTERIJ core (NPVoice::gen), with each program's level
// normalised (NP_NORM) and the pitch laws that turn a key into X for the tonal programs.
#pragma once
#include "kr_dsp.h"

namespace kr {

inline const char* npProgramName(int p) {
  static const char* N[20] = {"radioOhNo", "xModRingSqr", "XModRingSine", "CrossModRing", "resonoise", "grainGlitch", "clusterSaw", "pwCluster",
                              "PrimeCluster", "FibonacciCluster", "BasuraTotal", "Atari", "S_H", "CombNoise", "IceRain", "DroneBody",
                              "LogisticNoise", "HenonDust", "GlitchLoop", "MetallicNoise"};
  return p >= 0 && p < 20 ? N[p] : "";
}
inline double npNorm(int p) {
  static const double NP_NORM[20] = {0.74, 0.55, 0.85, 0.69, 0.97, 0.64, 1.07, 0.67, 1.13, 0.8, 0.42, 0.46, 0.64, 3.0, 1.8, 0.36, 0.62, 1.8, 1.02, 1.42};
  return p >= 0 && p < 20 ? NP_NORM[p] : 1;
}
// X for a frequency, for the tonal programs (the others: 0.5, and the key does not steer them)
inline bool npTonal(int prog) { switch (prog) { case 0: case 1: case 2: case 3: case 6: case 7: case 8: case 9: case 11: case 13: case 15: case 18: case 19: return true; default: return false; } }
inline double npX(int prog, double f) {
  auto L = [&](double base, double o) { return clampv(std::log2(std::max(f, 1.0) / base) / o, 0.0, 1.0); };
  switch (prog) {
    case 0: return L(20, 7); case 1: case 2: return L(20, 8.5); case 3: return L(30, 7); case 6: return L(20, 7); case 7: return L(25, 7);
    case 8: return L(20, 6); case 9: return L(25, 6); case 11: return L(0.5, 11); case 13: return L(30, 7.5); case 15: return L(30, 5); case 19: return L(150, 3); case 18: return L(55, 4);
    default: return 0.5;
  }
}

struct NPGen {
  Rng R{99}; double p[16] = {}, z[16] = {};
  SVF res2; std::vector<float> dl, gb; int dlw = 0;
  int gw = 0; double gr = 0, gc = 0, grate = 1;
  double s[4] = {}; uint32_t cnt = 0; double held = 0; uint32_t lfsr = 0xACE1; double hx = 0.1, hy = 0.1, lx = 0.31, br = 0;
  double a1[6] = {}, a2[6] = {}, y1[6] = {}, y2[6] = {}; int key = -1;
  double ia1[3] = {}, ia2[3] = {}, iy1[3] = {}, iy2[3] = {};
  NPGen() : dl(4096, 0.f), gb(16384, 0.f) {}
  void reset(uint32_t seed) {
    R = Rng(seed ? seed : 99);
    for (int i = 0; i < 16; i++) { p[i] = R.u(); z[i] = 0; }
    res2.reset(); std::fill(dl.begin(), dl.end(), 0.f); std::fill(gb.begin(), gb.end(), 0.f); dlw = 0;
    gw = 0; gr = 0; gc = 0; grate = 1; for (double& x : s) x = 0; cnt = 0; held = 0; lfsr = 0xACE1; hx = hy = 0.1; lx = 0.31; br = 0;
    for (int j = 0; j < 6; j++) a1[j] = a2[j] = y1[j] = y2[j] = 0;
    key = -1; for (int j = 0; j < 3; j++) ia1[j] = ia2[j] = iy1[j] = iy2[j] = 0;
  }
  double dlRead(double d) const { double r = dlw - d; while (r < 0) r += 4096; const int i = (int)r; const double f = r - i; const double y1_ = dl[(size_t)i], y2_ = dl[(size_t)((i + 1) & 4095)]; return y1_ + (y2_ - y1_) * f; }
  static double tri(double q) { return 1 - 4 * std::fabs(q - 0.5); }

  // n samples of program pg into b (not normalised)
  void gen(int pg, double X_, double Y_, float* b, int n, double SR) {
    const double SRT_ = 1.0 / SR;
    static const double PRIMES[16] = {2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53};
    static const double FIB[12] = {1, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 144};
    static const double BODY[6] = {1, 2.01, 2.97, 4.07, 5.11, 6.9};
    static const double HR[6] = {1, 1.4471, 1.617, 1.9265, 2.5028, 2.6637};
    double* zz = z; double* ss = s;
    switch (pg) {
      case 0: {  // radioOhNo - four cross-modulated pulses, ring-mixed
        const double f1 = 20 * std::exp2(X_ * 7), f2 = f1 * 1.47 + 3, f3 = 30 + Y_ * 600, f4 = 0.5 + Y_ * 30;
        for (int i = 0; i < n; i++) {
          p[3] += f4 * SRT_; if (p[3] >= 1) p[3] -= 1; const double s4 = p[3] < 0.5 ? 1 : -1;
          double d = f1 * (1 + 0.6 * Y_ * s4) * SRT_; p[0] += d; if (p[0] >= 1) p[0] -= 1; const double s1 = sqrBL(p[0], d);
          d = f2 * (1 + 0.9 * Y_ * s1) * SRT_; if (d < 0) d = 0; p[1] += d; if (p[1] >= 1) p[1] -= 1; const double s2 = sqrBL(p[1], std::max(d, 1e-5));
          d = f3 * (1 + 0.5 * s2) * SRT_; p[2] += d; if (p[2] >= 1) p[2] -= 1; const double s3 = p[2] < 0.5 ? 1 : -1;
          b[i] = (float)(0.3 * (s1 * s2 + s3 * 0.6 + s2 * s4 * 0.4));
        } break;
      }
      case 1: case 2: {  // xModRingSqr / XModRingSine - cross-FM pair, ring-modulated
        const double fa = 20 * std::exp2(X_ * 8.5), fb = 15 * std::exp2(Y_ * 8);
        for (int i = 0; i < n; i++) {
          double da = fa * (1 + 0.5 * ss[1] * Y_) * SRT_, db = fb * (1 + 0.5 * ss[0] * X_) * SRT_; if (da < 0) da = 0; if (db < 0) db = 0;
          p[0] += da; if (p[0] >= 1) p[0] -= 1; p[1] += db; if (p[1] >= 1) p[1] -= 1;
          if (pg == 1) { ss[0] = sqrBL(p[0], std::max(da, 1e-5)); ss[1] = sqrBL(p[1], std::max(db, 1e-5)); b[i] = (float)(ss[0] * ss[1] * 0.5); }
          else { ss[0] = std::sin(TAU * p[0] + Y_ * 2 * ss[1]); ss[1] = std::sin(TAU * p[1] + X_ * 2 * ss[0]); b[i] = (float)(ss[0] * ss[1] * 0.6); }
        } break;
      }
      case 3: {  // CrossModRing - four oscillators, two ring pairs, cross-patched
        const double f1 = 30 * std::exp2(X_ * 7), f2 = f1 * 1.33, f3 = 20 * std::exp2(Y_ * 7), f4 = f3 * 1.71;
        for (int i = 0; i < n; i++) {
          p[0] += f1 * SRT_; p[1] += f2 * (1 + 0.3 * ss[2]) * SRT_; p[2] += f3 * SRT_; p[3] += f4 * (1 + 0.4 * ss[0]) * SRT_;
          for (int j = 0; j < 4; j++) { if (p[j] >= 1) p[j] -= 1; if (p[j] < 0) p[j] += 1; }
          ss[0] = std::sin(TAU * p[0]); const double q2 = p[1] < 0.5 ? 1 : -1; ss[2] = std::sin(TAU * p[2]); const double q4 = p[3] < 0.5 ? 1 : -1;
          b[i] = (float)(0.4 * (ss[0] * q4 + ss[2] * q2));
        } break;
      }
      case 4: {  // resonoise - white noise through a resonant band-pass hopping on a square LFO
        const double lfo = 0.5 * std::exp2(Y_ * 6.3), c = 80 * std::exp2(X_ * 6.5);
        for (int i = 0; i < n; i++) {
          p[0] += lfo * SRT_; if (p[0] >= 1) p[0] -= 1;
          if ((cnt++ & 15) == 0) zz[0] = svfG(p[0] < 0.5 ? c : std::min(c * 2.7, 16000.0), SR);
          res2.run(R.b(), zz[0], 0.05); b[i] = (float)ftanh(res2.bp * 0.5);
        } break;
      }
      case 5: {  // grainGlitch - square wave through a stuttering grain buffer
        const double f = 40 * std::exp2(X_ * 6); const int L = (int)(200 + Y_ * 4000);
        for (int i = 0; i < n; i++) {
          p[0] += f * SRT_; if (p[0] >= 1) p[0] -= 1;
          gb[(size_t)gw] = p[0] < 0.5 ? 0.6f : -0.6f; gw = (gw + 1) & 16383;
          if (++gc >= L) { gc = 0; gr = (double)((gw - L - (int)(R.u() * 4000) + 16384 * 2) & 16383); static const double GR[5] = {0.5, 1, 1, 1.5, 2}; grate = GR[(int)(R.u() * 5)]; }
          gr += grate; if (gr >= 16384) gr -= 16384;
          const double w = std::sin(PI * gc / L);
          b[i] = (float)(gb[(size_t)gr] * w);
        } break;
      }
      case 6: {  // clusterSaw - sixteen saws spread from one base pitch
        const double base = 20 * std::exp2(X_ * 7), spread = Y_ * 0.25;
        for (int i = 0; i < n; i++) { double a = 0; for (int j = 0; j < 16; j++) { const double d = std::min(0.45, base * (1 + j * spread) * SRT_); double q = p[j] + d; if (q >= 1) q -= 1; p[j] = q; a += sawBL(q, d); } b[i] = (float)(a * 0.11); }
        break;
      }
      case 7: {  // pwCluster - six pulse waves with slowly breathing widths
        const double base = 25 * std::exp2(X_ * 7);
        for (int i = 0; i < n; i++) {
          double a = 0;
          for (int j = 0; j < 6; j++) {
            const double d = std::min(0.45, base * (1 + j * 0.17 * (0.2 + Y_)) * SRT_); double q = p[j] + d; if (q >= 1) q -= 1; p[j] = q;
            zz[j] += (0.07 + j * 0.031) * SRT_; if (zz[j] >= 1) zz[j] -= 1;
            const double w = 0.5 + 0.42 * Y_ * std::sin(TAU * zz[j]); a += q < w ? 1 : -1;
          }
          b[i] = (float)(a * 0.14);
        } break;
      }
      case 8: {  // PrimeCluster - sixteen triangles on prime-number ratios
        const double base = 20 * std::exp2(X_ * 6);
        for (int i = 0; i < n; i++) { double a = 0; for (int j = 0; j < 16; j++) { double q = p[j] + std::min(0.45, base * (1 + Y_ * (PRIMES[j] / 2 - 1) * 0.12) * SRT_); if (q >= 1) q -= 1; p[j] = q; a += tri(q); } b[i] = (float)(a * 0.1); }
        break;
      }
      case 9: {  // FibonacciCluster - twelve sines on Fibonacci offsets
        const double base = 25 * std::exp2(X_ * 6);
        for (int i = 0; i < n; i++) { double a = 0; for (int j = 0; j < 12; j++) { double q = p[j] + std::min(0.45, base * (1 + Y_ * FIB[j] / 24) * SRT_); if (q >= 1) q -= 1; p[j] = q; a += std::sin(TAU * q); } b[i] = (float)(a * 0.13); }
        break;
      }
      case 10: {  // BasuraTotal - clocked 16-bit LFSR, tap set chosen by Y
        static const uint32_t TAPS[4] = {0xB400, 0xD008, 0x6000, 0x8016};
        const double rate = 40 * std::exp2(X_ * 9.3) * SRT_; const uint32_t taps = TAPS[std::min(3, (int)(Y_ * 4))];
        for (int i = 0; i < n; i++) {
          p[0] += rate; while (p[0] >= 1) { p[0] -= 1; const uint32_t lsb = lfsr & 1; lfsr >>= 1; if (lsb) lfsr ^= taps; if (!lfsr) lfsr = 0xACE1; }
          zz[0] += ((lfsr & 1 ? 0.7 : -0.7) - zz[0]) * 0.5; b[i] = (float)zz[0];
        } break;
      }
      case 11: {  // Atari - astable square fires a monostable (punk console)
        const double fa = 0.5 * std::exp2(X_ * 11), w = (0.0005 + Y_ * 0.03) * SR;
        for (int i = 0; i < n; i++) {
          const double prev = p[0]; p[0] += fa * SRT_; if (p[0] >= 1) p[0] -= 1;
          if (prev < 0.5 && p[0] >= 0.5) zz[0] = w;
          b[i] = zz[0] > 0 ? 0.6f : -0.6f; if (zz[0] > 0) zz[0]--;
        } break;
      }
      case 12: {  // S_H - sample-and-hold noise steering a sine (computer bleeps)
        const double rate = std::exp2(X_ * 11) * SRT_;
        for (int i = 0; i < n; i++) {
          p[1] += rate; if (p[1] >= 1) { p[1] -= 1; held = R.b(); }
          zz[0] += (held - zz[0]) * 0.02;
          const double f = 110 * std::exp2(zz[0] * 3 * Y_ + 1); p[0] += f * SRT_; if (p[0] >= 1) p[0] -= 1; b[i] = (float)(std::sin(TAU * p[0]) * 0.6);
        } break;
      }
      case 13: {  // CombNoise - white noise into a tuned comb
        const double D = std::min(4000.0, SR / (30 * std::exp2(X_ * 7.5))), fbk = 0.5 + Y_ * 0.49, nrm = std::sqrt(1 - fbk);
        for (int i = 0; i < n; i++) { const double y = R.b() * 0.25 + fbk * dlRead(D); dl[(size_t)dlw] = (float)y; dlw = (dlw + 1) & 4095; b[i] = (float)(y * nrm); }
        break;
      }
      case 14: {  // IceRain - sparse impulses ring three high resonators at fresh pitches
        const double rate = (1 + Y_ * 60) * SRT_;
        for (int i = 0; i < n; i++) {
          double x = 0;
          if (R.u() < rate) {
            x = 1; for (int j = 0; j < 3; j++) { const double f = std::min(SR * 0.4, 1500 * std::exp2(R.u() * 2.5 + X_ * 1.2)), rr = std::exp(-1 / ((0.03 + R.u() * 0.06) * SR)); ia1[j] = 2 * rr * std::cos(TAU * f * SRT_); ia2[j] = rr * rr; }
          }
          double a = 0; for (int j = 0; j < 3; j++) { const double y = ia1[j] * iy1[j] - ia2[j] * iy2[j] + x * 0.06; iy2[j] = iy1[j]; iy1[j] = y; a += y; }
          b[i] = (float)a;
        } break;
      }
      case 15: {  // DroneBody - brown noise exciting a six-mode body
        const int k2 = (int)(X_ * 200) * 1000 + (int)(Y_ * 200);
        if (k2 != key) {
          key = k2; const double base = 30 * std::exp2(X_ * 5), rr = 1 - (0.0004 + (1 - Y_) * 0.004) * 2;
          for (int j = 0; j < 6; j++) { const double f = std::min(SR * 0.45, base * BODY[j]); a1[j] = 2 * rr * std::cos(TAU * f * SRT_); a2[j] = rr * rr; }
        }
        for (int i = 0; i < n; i++) {
          br = (br + 0.02 * R.b()) * 0.998; const double x = br;
          double a = 0; for (int j = 0; j < 6; j++) { const double y = a1[j] * y1[j] - a2[j] * y2[j] + x * 0.012 / (j + 1); y2[j] = y1[j]; y1[j] = y; a += y; }
          b[i] = (float)ftanh(a);
        } break;
      }
      case 16: {  // LogisticNoise - logistic map stepped at audio rate
        const double rate = 60 * std::exp2(X_ * 8.5) * SRT_, rr = 3.56 + Y_ * 0.44;
        for (int i = 0; i < n; i++) { p[0] += rate; while (p[0] >= 1) { p[0] -= 1; lx = rr * lx * (1 - lx); if (lx <= 0 || lx >= 1) lx = 0.31; } zz[0] += ((lx - 0.5) * 1.6 - zz[0]) * 0.3; b[i] = (float)zz[0]; }
        break;
      }
      case 17: {  // HenonDust - Henon map; only its excursions leave as impulses
        const double rate = 200 * std::exp2(X_ * 7) * SRT_, a = 1.15 + 0.25 * Y_;
        for (int i = 0; i < n; i++) {
          double x = 0; p[0] += rate;
          if (p[0] >= 1) { p[0] -= 1; const double nx = 1 - a * hx * hx + hy; hy = 0.3 * hx; hx = clampv(nx, -1.6, 1.6); if (std::fabs(hx) > 0.95) x = hx > 0 ? 1 : -1; }
          zz[0] = zz[0] * 0.92 + x; b[i] = (float)(zz[0] * 0.5);
        } break;
      }
      case 18: {  // GlitchLoop - a saw+noise source captured into a loop that skips
        const double f = 55 * std::exp2(X_ * 4); const int L = (int)(256 + Y_ * 12000);
        for (int i = 0; i < n; i++) {
          p[0] += f * SRT_; if (p[0] >= 1) p[0] -= 1; zz[1] += 0.7 * SRT_; if (zz[1] >= 1) zz[1] -= 1;
          const double src = (2 * p[0] - 1) * 0.5 + (zz[1] < 0.3 ? R.b() * 0.3 : 0);
          if (gc <= 0) { gr = (double)((gw - L + 16384) & 16383); gc = (double)L * (1 + (int)(R.u() * 4)); zz[2] = 0; }
          gb[(size_t)gw] = (float)src; gw = (gw + 1) & 16383;
          const int rp = ((int)(gr + zz[2])) & 16383; zz[2] += 1; if (zz[2] >= L) zz[2] = 0; gc--;
          b[i] = (float)(gb[(size_t)rp] * 0.9);
        } break;
      }
      default: {  // MetallicNoise - six squares on 808 ratios, ring-modulated by noise
        const double base = 150 * std::exp2(X_ * 3);
        for (int i = 0; i < n; i++) {
          double a = 0; for (int j = 0; j < 6; j++) { const double d = std::min(0.45, base * HR[j] * SRT_); double q = p[j] + d; if (q >= 1) q -= 1; p[j] = q; a += q < 0.5 ? 1 : -1; }
          b[i] = (float)(a * 0.14 * lerp(1, R.b(), Y_));
        }
      }
    }
  }
};

}  // namespace kr
