// KROES - small DSP building blocks shared by the modules.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace kr {

constexpr double PI = 3.141592653589793;
constexpr double TAU = 6.283185307179586;
constexpr double LN2 = 0.6931471805599453;

template <class T> inline T clampv(T x, T a, T b) { return x < a ? a : (x > b ? b : x); }
inline double lerp(double a, double b, double t) { return a + (b - a) * t; }
inline double mtof(double m) { return 440.0 * std::exp2((m - 69.0) / 12.0); }
inline double dbtoa(double db) { return std::pow(10.0, db / 20.0); }
inline double expmap(double t, double lo, double hi) { return lo * std::pow(hi / lo, clampv(t, 0.0, 1.0)); }
// a rational tanh (the Betonhart processors'): cheap, exact at 0, flat past |x| = 3
inline double ftanh(double x) { if (x > 3) return 1; if (x < -3) return -1; const double x2 = x * x; return x * (27 + x2) / (27 + 9 * x2); }
// per-sample multiplier that falls 60 dB in t seconds
inline double t60(double t, double sr) { return t <= 0 ? 0.0 : std::exp(-6.907755278982137 / (t * sr)); }
// per-sample multiplier of a time constant (falls to 1/e in tc seconds)
inline double tcoef(double tc, double sr) { return tc <= 0 ? 0.0 : std::exp(-1.0 / (tc * sr)); }
inline double polyblep(double t, double dt) {
  if (t < dt) { t /= dt; return t + t - t * t - 1; }
  if (t > 1 - dt) { t = (t - 1) / dt; return t * t + t + t + 1; }
  return 0;
}
inline double sawBL(double p, double dt) { return 2 * p - 1 - polyblep(p, dt); }
inline double sqrBL(double p, double dt) { double v = p < 0.5 ? 1 : -1; v += polyblep(p, dt); double p2 = p + 0.5; if (p2 >= 1) p2 -= 1; return v - polyblep(p2, dt); }
inline double pulseBL(double p, double dt, double w) {   // w: duty (0..1)
  double v = p < w ? 1 : -1; v += polyblep(p, dt); double p2 = p - w; if (p2 < 0) p2 += 1; v -= polyblep(p2, dt); return v - (2 * w - 1);
}
inline double triN(double p) { double q = p + 0.25; if (q >= 1) q -= 1; return 1 - 4 * std::fabs(q - 0.5); }
// the triangle with its two corners smoothed by the two-sample polyBLAMP (the integrated polyBLEP): stateless, so it
// has no DC to drift and follows FM and sync exactly. The slope turns by 8 (per unit of phase) at each corner.
inline double blamp3(double tau) { const double a = 1 - std::fabs(tau); return a > 0 ? a * a * a * (1.0 / 6) : 0.0; }
inline double triBL(double p, double dt) {
  double q = p + 0.25; if (q >= 1) q -= 1;
  double y = 1 - 4 * std::fabs(q - 0.5);
  if (!(dt > 1e-9) || dt >= 0.5) return y;
  const double inv = 1 / dt;
  y -= 8 * dt * blamp3((q - 0.5) * inv);                 // the peak, at q = 0.5
  y += 8 * dt * blamp3((q < 0.5 ? q : q - 1) * inv);     // the trough, at q = 0
  return y;
}

constexpr double T60K = 6.907755278982137;   // ln(1000): a T60 is this many time constants
inline double t60coef(double t60, double sr) { return t60 <= 0 ? 0.0 : std::exp(-T60K / (t60 * sr)); }
inline double ntanh(double x, double g) { return ftanh(g * x) / std::max(0.05, ftanh(g)); }
inline void panGains(double pan, double& gl, double& gr) {   // equal power, unity in the centre
  const double th = (clampv(pan, -1.0, 1.0) + 1) * 0.7853981633974483;
  gl = 1.4142135623730951 * std::cos(th); gr = 1.4142135623730951 * std::sin(th);
}

// flush denormals to zero while rendering (decaying filters otherwise crawl through the denormal range)
struct NoDenormals {
#if defined(__SSE__) || defined(__x86_64__) || defined(_M_X64)
  unsigned int old;
  NoDenormals() { old = __builtin_ia32_stmxcsr(); __builtin_ia32_ldmxcsr(old | 0x8040); }
  ~NoDenormals() { __builtin_ia32_ldmxcsr(old); }
#elif defined(__aarch64__)
  uint64_t old;
  NoDenormals() { asm volatile("mrs %0, fpcr" : "=r"(old)); const uint64_t n = old | (1ull << 24); asm volatile("msr fpcr, %0" : : "r"(n)); }
  ~NoDenormals() { asm volatile("msr fpcr, %0" : : "r"(old)); }
#else
  NoDenormals() {}
#endif
};

// ---------------------------------------------------------------- random numbers
struct Rng {   // xorshift32
  uint32_t s;
  explicit Rng(uint32_t seed = 1) : s(seed ? seed : 1) {}
  double u() { uint32_t x = s; x ^= x << 13; x ^= x >> 17; x ^= x << 5; s = x; return x / 4294967296.0; }
  double b() { return u() * 2 - 1; }
};
struct Mulberry {   // the page's mulberry32: the material generators use it, so a seed gives the page's material
  uint32_t a;
  explicit Mulberry(uint32_t seed = 0) : a(seed) {}
  double operator()() {
    a += 0x6D2B79F5u;
    uint32_t t = (a ^ (a >> 15)) * (1u | a);
    t = (t + ((t ^ (t >> 7)) * (61u | t))) ^ t;
    return (double)(t ^ (t >> 14)) / 4294967296.0;
  }
};

// ---------------------------------------------------------------- filters
inline double svfG(double fc, double sr) { double w = fc / sr; w = clampv(w, 0.00002, 0.46); return std::tan(PI * w); }
// state-variable filter with saturating integrators (the Betonhart filter: resonance stays bounded, it growls)
struct SVF {
  double c1 = 0, c2 = 0, lp = 0, bp = 0, hp = 0;
  void reset() { c1 = c2 = lp = bp = hp = 0; }
  void run(double x, double g, double k) {
    const double a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - c2, v1 = a1 * c1 + a2 * v3, v2 = c2 + a2 * c1 + a3 * v3;
    c1 = 6 * ftanh((2 * v1 - c1) * 0.16666667);
    double cc2 = 2 * v2 - c2; if (cc2 > 12) cc2 = 12; else if (cc2 < -12) cc2 = -12; c2 = cc2;
    lp = v2; bp = v1; hp = x - k * v1 - v2;
  }
};
// linear TPT state-variable filter
struct SVFLin {
  double c1 = 0, c2 = 0, lp = 0, bp = 0, hp = 0;
  void reset() { c1 = c2 = lp = bp = hp = 0; }
  void run(double x, double g, double k) {
    const double a1 = 1 / (1 + g * (g + k)), a2 = g * a1, a3 = g * a2;
    const double v3 = x - c2, v1 = a1 * c1 + a2 * v3, v2 = c2 + a2 * c1 + a3 * v3;
    c1 = 2 * v1 - c1; c2 = 2 * v2 - c2;
    if (!(c1 < 1e4 && c1 > -1e4 && c2 < 1e4 && c2 > -1e4)) { c1 = c2 = 0; }
    lp = v2; bp = v1; hp = x - k * v1 - v2;
  }
};
// RBJ biquad, transposed direct form II
struct Biquad {
  double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
  void reset() { z1 = z2 = 0; }
  double run(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
  void norm(double c0, double c1, double c2, double d0, double d1, double d2) { b0 = c0 / d0; b1 = c1 / d0; b2 = c2 / d0; a1 = d1 / d0; a2 = d2 / d0; }
  static void wcs(double f, double sr, double& c, double& s) { const double w = TAU * clampv(f, 1.0, sr * 0.49) / sr; c = std::cos(w); s = std::sin(w); }
  void lp(double f, double q, double sr) { double c, s; wcs(f, sr, c, s); const double al = s / (2 * q); norm((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al); }
  void hp(double f, double q, double sr) { double c, s; wcs(f, sr, c, s); const double al = s / (2 * q); norm((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al); }
  void bp(double f, double q, double sr) { double c, s; wcs(f, sr, c, s); const double al = s / (2 * q); norm(al, 0, -al, 1 + al, -2 * c, 1 - al); }
  void notch(double f, double q, double sr) { double c, s; wcs(f, sr, c, s); const double al = s / (2 * q); norm(1, -2 * c, 1, 1 + al, -2 * c, 1 - al); }
  void peak(double f, double q, double db, double sr) { double c, s; wcs(f, sr, c, s); const double A = std::pow(10, db / 40), al = s / (2 * q); norm(1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A); }
  void shelf(double f, double db, bool high, double sr) {
    double c, s; wcs(f, sr, c, s); const double A = std::pow(10, db / 40), sq = 2 * std::sqrt(A) * s / 2 * 1.4142135623730951, g = high ? -1 : 1;
    norm(A * ((A + 1) - g * (A - 1) * c + sq), g * 2 * A * ((A - 1) - g * (A + 1) * c), A * ((A + 1) - g * (A - 1) * c - sq),
         (A + 1) + g * (A - 1) * c + sq, -g * 2 * ((A - 1) + g * (A + 1) * c), (A + 1) + g * (A - 1) * c - sq);
  }
};
struct OnePole { double z = 0; double run(double x, double a) { z = x + a * (z - x); return z; } void reset() { z = 0; } };
inline double onepoleA(double fc, double sr) { return std::exp(-TAU * clampv(fc, 0.01, sr * 0.49) / sr); }
struct DCBlock { double x = 0, y = 0; double run(double in, double r = 0.9985) { const double o = in - x + r * y; x = in; y = o; return o; } void reset() { x = y = 0; } };

// ---------------------------------------------------------------- delay line
struct Delay {
  std::vector<float> b; int n = 1, w = 0;
  void init(int len) { n = std::max(4, len); b.assign((size_t)n, 0.f); w = 0; }
  void clear() { std::fill(b.begin(), b.end(), 0.f); }
  void write(double x) { b[(size_t)w] = (float)x; if (++w == n) w = 0; }
  // d samples ago (d >= 1 for a value written before this sample's write)
  double read(double d) const {
    double r = w - d; while (r < 0) r += n;
    const int i = (int)r; const double f = r - i;
    const double y1 = b[(size_t)i], y2 = b[(size_t)(i + 1 == n ? 0 : i + 1)];
    return y1 + (y2 - y1) * f;
  }
};
struct Allpass {
  Delay d; double len = 1, g = 0.7;
  void init(int l, double gain) { d.init(l + 4); len = l; g = gain; }
  double run(double x) { const double v = d.read(len); const double u = x + v * g; d.write(u); return v - u * g; }
};

// ---------------------------------------------------------------- noise colours
struct Pink {   // Paul Kellet's filter
  double b[7] = {};
  double run(double w) {
    b[0] = 0.99886 * b[0] + w * 0.0555179; b[1] = 0.99332 * b[1] + w * 0.0750759; b[2] = 0.969 * b[2] + w * 0.153852; b[3] = 0.8665 * b[3] + w * 0.3104856;
    b[4] = 0.55 * b[4] + w * 0.5329522; b[5] = -0.7616 * b[5] - w * 0.016898;
    const double o = (b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362) * 0.11; b[6] = w * 0.115926; return o;
  }
};

// ---------------------------------------------------------------- buffers (prints, impulse responses)
struct Buffer {
  std::vector<float> ch[2]; int channels = 1; double sr = 48000;
  size_t size() const { return ch[0].size(); }
  float at(int c, size_t i) const { return ch[c < channels ? c : 0][i]; }
};
using BufferPtr = std::shared_ptr<const Buffer>;

}  // namespace kr
