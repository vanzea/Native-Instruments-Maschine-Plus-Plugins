// KROES - prints: the material a patch renders into buffers when it loads (the chord print, the copy generations,
// the data bursts, the two grain textures, the impulse responses of the Space stage, the wavetables of the Wave
// oscillator), and the Program: a patch together with its material, ready for the audio thread. The same recipe
// at the same rate gives the same material, so it is generated once per process and shared.
#pragma once
#include <atomic>
#include <complex>
#include <cstdio>
#include <map>
#include <mutex>

#include "kr_dsp.h"
#include "kr_patch.h"

namespace kr {

inline std::shared_ptr<Buffer> makeBuffer(int channels, size_t frames, double sr) {
  auto b = std::make_shared<Buffer>(); b->channels = channels; b->sr = sr;
  for (int c = 0; c < channels; c++) b->ch[c].assign(frames, 0.f);
  return b;
}

// ---------------------------------------------------------------- the chord print (the GDT-1 stab's sample)
// per note two copies of a harmonic wave (1/n, rolled off by e^(-n/bright), random phases), detuned apart and drifting;
// a breath of band-passed noise; low-passed twice, high-passed, saturated, enveloped; peak 0.9; quantised. With the
// recipe's defaults this is the GDT-1's print exactly (the constants below that look odd keep it so).
inline BufferPtr chordPrint(const ChordRecipe& rc) {
  const double SR = rc.rate, dur = rc.length; const size_t N = (size_t)std::max(1.0, std::floor(SR * dur));
  Mulberry r(rc.seed ? rc.seed : 1);
  const double detune = rc.detune > 0 ? rc.detune : 5 + r() * 10;
  std::vector<int> notes = rc.notes;
  if (notes.empty()) notes = {60, 63, 67, 70};
  if (rc.sub) notes.insert(notes.begin(), notes[0] - 12);
  std::vector<double> sum(N, 0.0);
  const int NH = std::max(1, rc.harmonics), TL = 4096;
  std::vector<double> re((size_t)NH + 1), im((size_t)NH + 1);
  std::vector<double> tab(TL + 1, 0.0);
  for (int n : notes) for (int dt : {-1, 1}) {
    std::fill(re.begin(), re.end(), 0.0); std::fill(im.begin(), im.end(), 0.0);
    for (int h = 1; h <= NH; h++) { const double a = (1.0 / h) * std::exp(-h / rc.bright), ph = r() * TAU; re[(size_t)h] = a * std::cos(ph); im[(size_t)h] = a * std::sin(ph); }
    const double dv = dt * detune + rc.drift * (r() * 6 - 3), dv2 = dv + rc.drift * (r() * 10 - 5);
    const double f0 = mtof(n + rc.up);
    // the harmonics below Nyquist at this pitch (as a Web Audio oscillator plays a periodic wave), normalised to peak 1
    const int nh = std::max(1, std::min(NH, (int)std::floor(SR * 0.5 / (f0 * std::exp2(std::max(dv, dv2) / 1200)))));
    for (int i = 0; i < TL; i++) { const double x = TAU * i / TL; double s = 0; for (int h = 1; h <= nh; h++) s += re[(size_t)h] * std::cos(h * x) - im[(size_t)h] * std::sin(h * x); tab[(size_t)i] = s; }
    double pk = 0; for (int i = 0; i < TL; i++) pk = std::max(pk, std::fabs(tab[(size_t)i]));
    for (int i = 0; i < TL; i++) tab[(size_t)i] /= (pk > 0 ? pk : 1);
    tab[TL] = tab[0];
    double ph = 0;
    for (size_t i = 0; i < N; i++) {
      const double t = i / SR, cents = t < 0.25 ? dv : dv2 + (dv - dv2) * std::exp(-(t - 0.25) / 1.1);
      const double p = ph * TL; const int k = (int)p; const double fr = p - k;
      sum[i] += tab[(size_t)k] + (tab[(size_t)k + 1] - tab[(size_t)k]) * fr;
      ph += f0 * std::exp2(cents / 1200) / SR; ph -= std::floor(ph);
    }
  }
  // the noise breath: white through a band-pass at 880 Hz (Q 0.6)
  { Biquad nf; nf.bp(880, 0.6, SR); for (size_t i = 0; i < N; i++) sum[i] += nf.run(r() * 2 - 1) * rc.noise; }
  // filters (Web Audio low-/high-pass Q is in dB), shaper, envelope
  Biquad lp1, lp2, hp; lp1.lp(rc.tone, std::pow(10, 0.55 / 20), SR); lp2.lp(rc.tone * 2900 / 2400, std::pow(10, 0.55 / 20), SR); hp.hp(rc.lowcut, std::pow(10, 0.7 / 20), SR);
  auto b = makeBuffer(1, N, SR); float* d = b->ch[0].data();
  const double drv = std::max(1e-3, rc.drive), tn = std::tanh(drv);
  const double s7 = rc.sustain == 0.3 ? 0.7 : 1 - rc.sustain;   // (the GDT-1 wrote 0.7 here: 1 - 0.3 is a hair off it)
  const double d0 = std::max(rc.attack, 0.03);                  // the decay starts after the attack and a short hold
  const double eRel = rc.sustain + s7 * std::exp(-(std::max(rc.hold, d0) - d0) / rc.decay);
  double env = 0;
  for (size_t i = 0; i < N; i++) {
    const double t = i / SR;
    double x = hp.run(lp2.run(lp1.run(sum[i] * 0.15)));
    x = std::tanh(drv * x) / tn;
    if (t < rc.attack) env = t / rc.attack;
    else if (t < d0) env = 1;
    else if (t < rc.hold) env = rc.sustain + (1 - rc.sustain) * std::exp(-(t - d0) / rc.decay);
    else env = eRel * std::exp(-(t - std::max(rc.hold, d0)) / rc.release);
    d[i] = (float)(x * env);
  }
  double pk = 0; for (size_t i = 0; i < N; i++) pk = std::max(pk, (double)std::fabs(d[i]));
  const double q = std::exp2(std::max(1, rc.bits) - 1), s = 0.9 / (pk > 0 ? pk : 1);
  for (size_t i = 0; i < N; i++) d[i] = (float)(std::floor((d[i] * s + (r() - 0.5) / q) * q + 0.5) / q);
  return b;
}

// ---------------------------------------------------------------- copy generations (xerrox/unit): a four-partial tone
// and five copies of it, each held, requantised, hissier and duller than the last
inline std::vector<BufferPtr> copyPrints(double sr, const CopyRecipe& rc) {
  Mulberry r(rc.seed);
  const size_t len = (size_t)std::max(1.0, std::floor(sr * rc.length));
  std::vector<float> d(len, 0.f);
  const double rb = r(), base = rc.pitch > 0 ? rc.pitch : 170 + rb * 130, rt1 = 1.5 + r() * 0.02;
  const double parts[4][2] = {{1, 0.5}, {rt1, 0.3}, {2.02, 0.2}, {2.98, 0.12}};
  for (auto& p : parts) {
    const double w = TAU * base * p[0] / sr, ph = r() * TAU, lf = 0.05 + r() * 0.15;
    for (size_t i = 0; i < len; i++) {
      const double env = 0.5 - 0.5 * std::cos(TAU * i / len), lfo = (1 - rc.tremolo) + rc.tremolo * std::sin(TAU * lf * i / sr + ph);
      d[i] = (float)(d[i] + std::sin(w * i + ph) * p[1] * env * lfo);
    }
  }
  auto toBuf = [&](const std::vector<float>& a) { auto b = makeBuffer(1, a.size(), sr); b->ch[0] = a; return BufferPtr(b); };
  std::vector<BufferPtr> gens = {toBuf(d)};
  std::vector<float> cur = d;
  const double hiss = 0.0045 * rc.hiss, k = 0.28 / std::max(0.01, rc.dull);
  for (int g = 1; g <= 5; g++) {
    std::vector<float> out(cur.size());
    const int hold = std::max(1, (int)std::lround(1 + g * rc.wear)), levels = std::max(5, (int)std::lround(48 / std::exp2(g * rc.wear)));
    double lp = 0, held = 0;
    for (size_t i = 0; i < cur.size(); i++) {
      if (i % (size_t)hold == 0) held = cur[i];
      double v = std::floor(held * levels + 0.5) / levels;
      v += (r() * 2 - 1) * hiss * g;
      lp += k * (v - lp);
      out[i] = (float)lp;
    }
    gens.push_back(toBuf(out)); cur = out;
  }
  return gens;
}

// ---------------------------------------------------------------- data bursts (xerrox/unit): ramps, steps, noise, gaps
inline std::vector<BufferPtr> dataPrints(double sr, const DataRecipe& rc) {
  Mulberry r(rc.seed);
  // how often each kind of block comes (the original: 35, 25, 25 and 15 in a hundred)
  double c1 = 0.35, c2 = 0.6, c3 = 0.85;
  if (rc.ramps != 1 || rc.steps != 1 || rc.noise != 1 || rc.gaps != 1) {
    const double w[4] = {0.35 * rc.ramps, 0.25 * rc.steps, 0.25 * rc.noise, 0.15 * rc.gaps}, t = std::max(1e-9, w[0] + w[1] + w[2] + w[3]);
    c1 = w[0] / t; c2 = (w[0] + w[1]) / t; c3 = (w[0] + w[1] + w[2]) / t;
  }
  std::vector<BufferPtr> out;
  for (int n = 0; n < std::max(1, rc.count); n++) {
    const size_t len = (size_t)std::max(1.0, std::floor(sr * (0.4 + r() * 0.8) * rc.length));
    auto b = makeBuffer(1, len, sr); float* d = b->ch[0].data(); size_t i = 0;
    while (i < len) {
      const int bl = std::max(1, (int)std::floor((200 + r() * 1800) * rc.block)); const double kind = r();
      if (kind < c1) { const int p = (int)std::floor(8 + r() * 80); for (int j = 0; j < bl && i < len; j++, i++) d[i] = (float)(((double)(j % p) / p * 2 - 1) * 0.5); }
      else if (kind < c2) { const double v = (r() * 2 - 1) * 0.4; for (int j = 0; j < bl && i < len; j++, i++) d[i] = (float)v; }
      else if (kind < c3) { for (int j = 0; j < bl && i < len; j++, i++) d[i] = (float)((r() * 2 - 1) * 0.45); }
      else i += (size_t)bl;
    }
    out.push_back(b);
  }
  return out;
}

// ---------------------------------------------------------------- grain textures (Rumble Rack): HAZE, a drifting harmonic
// pad over filtered noise, and METAL, struck bars
inline void finishTexture(float* out, size_t N, double sr) {
  double pk = 0; for (size_t i = 0; i < N; i++) pk = std::max(pk, (double)std::fabs(out[i]));
  const double g = pk > 1e-6 ? 0.85 / pk : 1; const size_t fade = (size_t)(sr * 0.02);
  for (size_t i = 0; i < N; i++) { double w = 1; if (i < fade) w = (double)i / fade; else if (i > N - fade) w = (double)(N - i) / fade; out[i] = (float)(out[i] * (g * w)); }
}
inline BufferPtr hazePrint(double sr, const HazeRecipe& rc) {
  const size_t N = (size_t)(sr * std::max(0.1, rc.length));
  auto b = makeBuffer(1, N, sr); float* out = b->ch[0].data(); Mulberry r(rc.seed);
  struct Part { double rt, det, ph, lr, lp, a; };
  std::vector<Part> parts;
  for (double rt : {1.0, 1.5, 2.0, 3.0, 4.0, 5.0, 6.0, 8.0}) { Part p; p.rt = rt; p.det = 1 + (r() - 0.5) * 0.006; p.ph = r() * 6.28; p.lr = (0.03 + r() * 0.13) * rc.drift; p.lp = r() * 6.28; p.a = 1 / std::pow(rt, rc.bright); parts.push_back(p); }
  double lp = 0, lp2 = 0; const double tone = 0.12 * rc.tone, noise = 0.5 * rc.noise;
  for (size_t i = 0; i < N; i++) {
    const double t = i / sr; double v = 0;
    for (const Part& p : parts) v += std::sin(TAU * rc.hz * p.rt * p.det * t + p.ph) * p.a * (0.45 + 0.55 * std::sin(TAU * p.lr * t + p.lp));
    const double nz = r() * 2 - 1; lp += (nz - lp) * rc.color; lp2 += (lp - lp2) * rc.color; out[i] = (float)(v * tone + lp2 * noise);
  }
  finishTexture(out, N, sr);
  return b;
}
inline BufferPtr metalPrint(double sr, const MetalRecipe& rc) {
  const double dur = std::max(0.1, rc.length); const size_t N = (size_t)(sr * dur);
  auto b = makeBuffer(1, N, sr); float* out = b->ch[0].data(); Mulberry r(rc.seed);
  static const double ratios[8] = {1, 1.41, 1.93, 2.57, 3.17, 4.03, 5.31, 6.77};
  const double rb = r(), base = rc.pitch > 0 ? rc.pitch : 180 + rb * 90;
  for (int h = 0; h < std::max(1, rc.bars); h++) {
    const size_t st = (size_t)(r() * dur * sr); const double f0 = base * (0.5 + r() * 1.8 * rc.spread), dd = (0.4 + r() * 2.4) * rc.decay, aa = 0.35 + r() * 0.65;
    for (int ri = 0; ri < 8; ri++) {
      const double f = f0 * ratios[ri] * (1 + (r() - 0.5) * 0.01); if (f > sr * 0.45) continue;
      const double dec = dd / (1 + ri * 0.55), amp = aa / std::pow(ri + 1, rc.ring);
      const size_t len = std::min(N - std::min(N, st), (size_t)(dec * 4 * sr)); const double ph = r() * 6.28, w = TAU * f / sr, k = std::exp(-1 / (dec * sr));
      double e = amp * 0.16; for (size_t i = 0; i < len; i++) { out[st + i] = (float)(out[st + i] + std::sin(w * i + ph) * e); e *= k; }
    }
  }
  finishTexture(out, N, sr);
  return b;
}

// ---------------------------------------------------------------- impulse responses of the Space stage
inline BufferPtr springIR(double sr, double sec, uint32_t seedA, uint32_t seedB) {
  const size_t n = (size_t)std::floor(sec * sr);
  auto b = makeBuffer(2, n, sr); Mulberry r(seedA), r2(seedB);
  for (int ch = 0; ch < 2; ch++) {
    float* d = b->ch[ch].data();
    const double cf = ch ? 2380 : 2600, cd = ch ? 2.0 : 2.2;
    for (size_t i = 0; i < n; i++) {
      const double t = i / sr, env = std::exp(-3.1 * t / sec), nz = (ch ? r2() : r()) * 2 - 1;
      d[i] = (float)(nz * env * 0.5 + std::sin(TAU * (cf * std::exp(-cd * t) + 180) * t + ch * 1.7) * env * 0.11 * std::exp(-6 * t));
    }
    const size_t comb = (size_t)std::floor((ch ? 0.0041 : 0.0035) * sr);
    for (size_t i = comb; i < n; i++) d[i] = (float)(d[i] + d[i - comb] * 0.34);
  }
  return b;
}
inline BufferPtr hallIR(double sr, double sec, uint32_t seed) {
  const size_t n = (size_t)std::floor(sec * sr);
  auto b = makeBuffer(2, n, sr); Mulberry r(seed);
  for (int ch = 0; ch < 2; ch++) {
    float* d = b->ch[ch].data(); double lp = 0;
    for (size_t i = 0; i < n; i++) {
      const double t = i / sr, env = std::pow(1 - t / sec, 2.1), damp = 0.12 + 0.5 * (t / sec);
      lp += ((r() * 2 - 1) - lp) * (1 - damp * 0.9);
      d[i] = (float)(lp * env * 0.7);
    }
  }
  return b;
}
inline BufferPtr industrialIR(double sr, uint32_t seed) {
  Mulberry r(seed);
  const double sec = 2.4 + r() * 1.2; const size_t n = (size_t)std::floor(sec * sr);
  auto b = makeBuffer(2, n, sr);
  struct Mode { double f, a; }; std::vector<Mode> modes; const int nm = 2 + (int)std::floor(r() * 2);
  for (int k = 0; k < nm; k++) { const double f = 90 + r() * 810, a = 0.1 + r() * 0.25; modes.push_back({f, a}); }
  for (int ch = 0; ch < 2; ch++) {
    float* d = b->ch[ch].data(); double lp = 0;
    for (size_t i = 0; i < n; i++) {
      const double t = i / sr; double s = r() * 2 - 1;
      lp += 0.18 * (s - lp); s = lp;
      double m = 0; for (const auto& md : modes) m += md.a * std::sin(TAU * md.f * t) * std::exp(-t * 2.2);
      d[i] = (float)((s * 0.9 + m) * std::exp(-t * (3.4 / sec)) * (i < 400 ? i / 400.0 : 1) * 0.6);
    }
  }
  return b;
}
inline BufferPtr roomIR(double sr, double sec, uint32_t seedA, uint32_t seedB) {
  const size_t n = (size_t)std::floor(sec * sr);
  auto b = makeBuffer(2, n, sr); Mulberry rA(seedA), rB(seedB);
  for (int ch = 0; ch < 2; ch++) {
    float* d = b->ch[ch].data(); Mulberry& r = ch ? rB : rA;
    for (int k = 0; k < 7; k++) {
      const size_t i = (size_t)std::floor((0.003 + r() * 0.03) * sr);
      const double sg = r() < 0.5 ? -1 : 1, amp = 0.45 + 0.55 * r();
      if (i < n) d[i] = (float)(d[i] + sg * amp * (1 - i / (0.04 * sr)) * 0.8);
    }
    double lp = 0;
    for (size_t i = (size_t)std::floor(0.006 * sr); i < n; i++) {
      const double t = i / sr, a = 0.6 - 0.4 * (t / sec);
      lp += a * ((r() * 2 - 1) - lp);
      d[i] = (float)(d[i] + lp * std::exp(-6.9 * t / sec) * 0.45 * std::min(1.0, (t - 0.006) / 0.01));
    }
  }
  return b;
}
// the impulse response of a Space mode: its seed picks the material; size stretches its length around the original's
inline BufferPtr spaceIR(int mode, double sr, int seed, double size) {
  const double k = 0.5 + size;   // size 0.5: the original length
  const uint32_t s = (uint32_t)seed * 2654435761u + 0x5EEDu;
  switch (mode) {
    case SP_SPRING: return springIR(sr, 1.5 * k, s ^ 0x5EED, s ^ 0x5B12);
    case SP_HALL: return hallIR(sr, 2.8 * k, s);
    case SP_INDUSTRIAL: return industrialIR(sr, s);
    case SP_ROOM: return roomIR(sr, 0.42 * k, 0x0A11 + (uint32_t)seed - 7, 0x0B22 + (uint32_t)seed - 7);
    default: return nullptr;
  }
}

// ---------------------------------------------------------------- wavetables of the Wave oscillator
// a harmonic spectrum (1/n^slope, rolled off by e^(-n/bright), odd/even balance, phases from the seed), one table per
// octave so that no harmonic passes Nyquist
struct Wavetable {
  static constexpr int LEN = 2048, OCT = 11;
  std::vector<float> t[OCT];   // t[k]: harmonics for fundamentals up to 20 Hz * 2^k
  const std::vector<float>& forFreq(double f, double sr) const {
    int k = 0; while (k < OCT - 1 && f * 1.0001 > 20.0 * std::exp2(k) * (sr / 44100.0)) k++;
    return t[k];
  }
};
inline std::shared_ptr<const Wavetable> makeWavetable(int harm, double slope, double bright, double odd, uint32_t seed, double sr) {
  auto w = std::make_shared<Wavetable>(); Mulberry r(seed ? seed : 1);
  std::vector<double> amp((size_t)harm + 1), ph((size_t)harm + 1);
  for (int h = 1; h <= harm; h++) {
    double a = std::pow((double)h, -slope) * std::exp(-h / std::max(0.5, bright));
    if (h > 1) a *= (h & 1) ? std::min(1.0, 2 * (1 - odd)) : std::min(1.0, 2 * odd);
    amp[(size_t)h] = a; ph[(size_t)h] = h == 1 ? 0 : r() * TAU;
  }
  for (int k = 0; k < Wavetable::OCT; k++) {
    const double fmax = 20.0 * std::exp2(k) * (sr / 44100.0);
    const int nh = std::max(1, std::min(harm, (int)std::floor(sr * 0.45 / fmax)));
    std::vector<float>& tab = w->t[k]; tab.assign(Wavetable::LEN + 1, 0.f);
    std::vector<double> acc(Wavetable::LEN, 0.0);
    for (int h = 1; h <= nh; h++) for (int i = 0; i < Wavetable::LEN; i++) acc[(size_t)i] += amp[(size_t)h] * std::sin(TAU * h * i / Wavetable::LEN + ph[(size_t)h]);
    double pk = 0; for (double x : acc) pk = std::max(pk, std::fabs(x));
    for (int i = 0; i < Wavetable::LEN; i++) tab[(size_t)i] = (float)(acc[(size_t)i] / (pk > 0 ? pk : 1));
    tab[Wavetable::LEN] = tab[0];
  }
  return w;
}

// ---------------------------------------------------------------- FFT (radix 2, in place) and convolution kernels
using cd = std::complex<double>;
struct FFT {
  int n = 0; std::vector<int> rev; std::vector<cd> tw;
  void init(int size) {
    n = size; rev.assign((size_t)n, 0); tw.resize((size_t)n / 2);
    int bits = 0; while ((1 << bits) < n) bits++;
    for (int i = 0; i < n; i++) { int r = 0; for (int b = 0; b < bits; b++) if (i & (1 << b)) r |= 1 << (bits - 1 - b); rev[(size_t)i] = r; }
    for (int i = 0; i < n / 2; i++) tw[(size_t)i] = std::polar(1.0, -TAU * i / n);
  }
  void run(cd* a, bool inverse) const {
    for (int i = 0; i < n; i++) if (i < rev[(size_t)i]) std::swap(a[i], a[rev[(size_t)i]]);
    for (int len = 2; len <= n; len <<= 1) {
      const int step = n / len, half = len / 2;
      for (int i = 0; i < n; i += len)
        for (int j = 0; j < half; j++) {
          cd w = tw[(size_t)(j * step)]; if (inverse) w = std::conj(w);
          const cd u = a[i + j], v = a[i + j + half] * w;
          a[i + j] = u + v; a[i + j + half] = u - v;
        }
    }
    if (inverse) { const double s = 1.0 / n; for (int i = 0; i < n; i++) a[i] *= s; }
  }
};
// an impulse response cut into 512-frame partitions, each partition's spectrum (1024-point FFT), as separate real and
// imaginary float arrays (the convolver's multiply-accumulate then vectorises)
struct ConvKernel { static constexpr int B = 512, N = 1024, BINS = 513; int P = 0, irCh = 0; size_t irLen = 0; std::vector<float> re[2], im[2]; };
inline std::shared_ptr<const ConvKernel> makeKernel(const BufferPtr& ir) {
  auto K = std::make_shared<ConvKernel>(); if (!ir || ir->size() == 0) return K;
  FFT fft; fft.init(ConvKernel::N); std::vector<cd> work(ConvKernel::N);
  K->irCh = ir->channels; K->irLen = ir->size(); K->P = (int)((K->irLen + ConvKernel::B - 1) / ConvKernel::B);
  // normalised as a Web Audio convolver normalises (Chromium's CalculateNormalizationScale): by the IR's RMS power,
  // calibrated to -58 dB, scaled by 44.1 kHz over the rate - the page's spaces sound at that level
  double power = 0; for (int c = 0; c < K->irCh; c++) for (float v : ir->ch[c]) power += (double)v * v;
  power = std::sqrt(power / (K->irCh * (double)K->irLen)); if (!(power >= 0.000125)) power = 0.000125;
  const double scale = 1 / power * std::pow(10.0, -58.0 * 0.05) * 44100.0 / ir->sr;
  for (int c = 0; c < K->irCh; c++) {
    K->re[c].assign((size_t)K->P * ConvKernel::BINS, 0.f); K->im[c].assign((size_t)K->P * ConvKernel::BINS, 0.f);
    for (int p = 0; p < K->P; p++) {
      for (int i = 0; i < ConvKernel::N; i++) { const size_t k = (size_t)p * ConvKernel::B + (size_t)i; work[(size_t)i] = cd(i < ConvKernel::B && k < K->irLen ? ir->ch[c][k] * scale : 0.0, 0.0); }
      fft.run(work.data(), false);
      for (int k = 0; k < ConvKernel::BINS; k++) { K->re[c][(size_t)p * ConvKernel::BINS + (size_t)k] = (float)work[(size_t)k].real(); K->im[c][(size_t)p * ConvKernel::BINS + (size_t)k] = (float)work[(size_t)k].imag(); }
    }
  }
  return K;
}

// ---------------------------------------------------------------- the material cache (shared by every engine)
// up to 96 pieces and 256 MB; the least recently used go first (engines keep what they hold)
inline size_t bytesOf(const Buffer& b) { return (b.ch[0].size() + b.ch[1].size()) * sizeof(float); }
inline size_t bytesOf(const std::vector<BufferPtr>& l) { size_t n = 0; for (const auto& b : l) if (b) n += bytesOf(*b); return n; }
inline size_t bytesOf(const Wavetable& w) { size_t n = 0; for (const auto& t : w.t) n += t.size() * sizeof(float); return n; }
inline size_t bytesOf(const ConvKernel& k) { size_t n = 0; for (int c = 0; c < 2; c++) n += (k.re[c].size() + k.im[c].size()) * sizeof(float); return n; }
struct PrintCache {
  static constexpr size_t MAX_ITEMS = 96, MAX_BYTES = (size_t)256 << 20;
  std::mutex lock;
  struct Item { std::shared_ptr<const void> v; uint64_t used = 0; size_t bytes = 0; };
  std::map<std::string, Item> items; uint64_t clock = 0; size_t total = 0;
  template <class T, class F> std::shared_ptr<const T> get(const std::string& key, F make) {
    {
      std::lock_guard<std::mutex> g(lock);
      auto it = items.find(key);
      if (it != items.end()) { it->second.used = ++clock; return std::static_pointer_cast<const T>(it->second.v); }
    }
    std::shared_ptr<const T> v = make();   // made outside the lock: other engines keep going
    const size_t bytes = v ? bytesOf(*v) : 0;
    std::lock_guard<std::mutex> g(lock);
    auto it = items.find(key);
    if (it != items.end()) { it->second.used = ++clock; return std::static_pointer_cast<const T>(it->second.v); }   // (made meanwhile)
    while (!items.empty() && (items.size() >= MAX_ITEMS || total + bytes > MAX_BYTES)) {
      auto old = items.begin();
      for (auto i = items.begin(); i != items.end(); ++i) if (i->second.used < old->second.used) old = i;
      total -= old->second.bytes; items.erase(old);
    }
    items[key] = Item{v, ++clock, bytes}; total += bytes;
    return v;
  }
  static PrintCache& instance() { static PrintCache c; return c; }
};
using BufferList = std::vector<BufferPtr>;

// ---------------------------------------------------------------- the program: a patch and its material
struct Program;
using ProgramPtr = std::shared_ptr<const Program>;
struct Program {
  PatchPtr patch;
  uint64_t identity = 0;   // the same patch being edited keeps its identity; a different patch gets a new one
  double sr = 48000;
  BufferPtr chord, haze, metal;
  std::shared_ptr<const BufferList> copy, data;
  std::shared_ptr<const Wavetable> wave[2];
  BufferPtr ir, springIr;  // the impulse responses of the Space stage (spring, hall, industrial, room) and of the Spring
  std::shared_ptr<const ConvKernel> spaceK, springK;
  int spaceInputs = 2;     // the Space convolver's inputs: 1 (spring, room: a mono send) or 2
  mutable std::array<float, NUM_PARAMS> live{};   // the values the voices play: the patch with its macros applied
  mutable uint32_t liveVersion = 0;               // (written by the engine that plays the program, on its audio thread)
  std::array<ProgramPtr, 128> kit{};   // a kit: the program of each key's piece
  std::array<int, 128> kitNote{}; std::array<float, 128> kitVel{};

  const Buffer* sample(int src, int index) const {
    switch (src) {
      case S_CHORD: return chord.get();
      case S_COPY: return copy && !copy->empty() ? (*copy)[(size_t)std::min(index, (int)copy->size() - 1)].get() : nullptr;
      case S_DATA: return data && !data->empty() ? (*data)[(size_t)std::min(index, (int)data->size() - 1)].get() : nullptr;
      case S_HAZE: return haze.get();
      case S_METAL: return metal.get();
      default: return nullptr;
    }
  }
  int sampleCount(int src) const { return src == S_COPY ? (copy ? (int)copy->size() : 0) : src == S_DATA ? (data ? (int)data->size() : 0) : 1; }
};

inline std::string fmtKey(double x) { char b[48]; std::snprintf(b, sizeof b, "%.9g", x); return b; }
inline uint64_t nextIdentity() { static std::atomic<uint64_t> n{1}; return n++; }

// build a program (off the audio thread: printing can take a few hundred milliseconds the first time)
inline ProgramPtr buildProgram(PatchPtr patch, double sr, uint64_t identity = 0, const Program* reuse = nullptr, bool withRack = true) {
  auto P = std::make_shared<Program>();
  P->patch = patch; P->sr = sr; P->identity = identity ? identity : nextIdentity();
  const Patch& p = *patch; PrintCache& C = PrintCache::instance();
  const std::string R = fmtKey(sr) + "|";
  bool needs[5] = {};
  for (int o = 0; o < 2; o++) {
    if (p.get(kp::osc(o, kp::OSC1_ON)) < 0.5f) continue;
    const int mode = (int)p.get(kp::osc(o, kp::OSC1_MODE));
    if (mode == OSC_SAMPLE) {
      const int src = (int)p.get(kp::osc(o, kp::OSC1_SRC));
      if (src >= 0 && src < 5) needs[src] = true;
      if (p.get(kp::osc(o, kp::OSC1_GRAIN)) > 0.5f) { needs[S_HAZE] = needs[S_HAZE] || src == S_HAZE || src == S_METAL; needs[S_METAL] = needs[S_METAL] || src == S_HAZE || src == S_METAL; }
    }
    if (mode == OSC_WAVE) {
      const int harm = (int)p.get(kp::osc(o, kp::OSC1_HARM)); const double sl = p.get(kp::osc(o, kp::OSC1_SLOPE)), br = p.get(kp::osc(o, kp::OSC1_BRIGHT)), od = p.get(kp::osc(o, kp::OSC1_ODD));
      const uint32_t sd = (uint32_t)p.get(kp::osc(o, kp::OSC1_SEED));
      const std::string key = "wave|" + R + std::to_string(harm) + "|" + fmtKey(sl) + "|" + fmtKey(br) + "|" + fmtKey(od) + "|" + std::to_string(sd);
      P->wave[o] = C.get<Wavetable>(key, [&] { return makeWavetable(harm, sl, br, od, sd, sr); });
    }
  }
  const ChordRecipe& cr = p.prints.chord;
  if (needs[S_CHORD]) {
    const std::string key = printKey(p.prints, PR_CHORD);   // (printed at its own rate: the same for every engine)
    if (reuse && reuse->chord && reuse->patch && printKey(reuse->patch->prints, PR_CHORD) == key) P->chord = reuse->chord;
    else P->chord = C.get<Buffer>(key, [&] { return chordPrint(cr); });
  }
  if (needs[S_COPY]) P->copy = C.get<BufferList>(R + printKey(p.prints, PR_COPY), [&] { return std::make_shared<const BufferList>(copyPrints(sr, p.prints.copy)); });
  if (needs[S_DATA]) P->data = C.get<BufferList>(R + printKey(p.prints, PR_DATA), [&] { return std::make_shared<const BufferList>(dataPrints(sr, p.prints.data)); });
  if (needs[S_HAZE]) P->haze = C.get<Buffer>(R + printKey(p.prints, PR_HAZE), [&] { return hazePrint(sr, p.prints.haze); });
  if (needs[S_METAL]) P->metal = C.get<Buffer>(R + printKey(p.prints, PR_METAL), [&] { return metalPrint(sr, p.prints.metal); });
  // the space stage (a kit's comes from the kit patch itself)
  const int sm = (int)p.get(kp::SPACE_MODE);
  if (withRack && sm != SP_FDN) {
    const int seed = (int)p.get(kp::SPACE_SEED); const double size = p.get(kp::SPACE_SIZE);
    const std::string key = "ir|" + R + std::to_string(sm) + "|" + std::to_string(seed) + "|" + fmtKey(size);
    P->ir = C.get<Buffer>(key, [&] { return spaceIR(sm, sr, seed, size); });
    P->spaceK = C.get<ConvKernel>("k" + key, [&] { return makeKernel(P->ir); });
    P->spaceInputs = (sm == SP_SPRING || sm == SP_ROOM) ? 1 : 2;
  }
  if (withRack) {
    const int seed = (int)p.get(kp::SPRING_SEED); const double len = p.get(kp::SPRING_LEN);
    const std::string key = "spring|" + R + std::to_string(seed) + "|" + fmtKey(len);
    const uint32_t s = (uint32_t)seed * 2654435761u + 0x5EEDu;
    P->springIr = C.get<Buffer>(key, [&] { return springIR(sr, len, s ^ 0x5EED, s ^ 0x5B12); });
    P->springK = C.get<ConvKernel>("k" + key, [&] { return makeKernel(P->springIr); });
  }
  std::copy(p.v.begin(), p.v.end(), P->live.begin());
  if ((int)p.get(kp::PLAY_MODE) == PM_KIT) {
    for (const KitPiece& k : p.kit) {
      if (k.key < 0 || k.key > 127 || !k.patch) continue;
      const Program* old = reuse && reuse->kit[(size_t)k.key] ? reuse->kit[(size_t)k.key].get() : nullptr;
      P->kit[(size_t)k.key] = buildProgram(k.patch, sr, old ? old->identity : 0, old, false);
      P->kitNote[(size_t)k.key] = k.note; P->kitVel[(size_t)k.key] = k.vel;
    }
  }
  return P;
}

}  // namespace kr
