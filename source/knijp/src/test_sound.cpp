// Does the version without FMA sound like the original? This program renders the same signals through
// the engine; build it once against the unchanged FCompressor with AVX2 and FMA, once against ours, and
// compare the two outputs with tools/compare_sound.py. Usage: test_sound out.f32
// Copyright (C) 2026 Jeroen van Zutphen. Licence: GPL-3.0.
#include "fcdsp/engine/EngineHost.h"
#include "fcdsp/modes/Registry.h"
#include "fcdsp/params/HostParams.h"
#include "fcdsp/params/Resolve.h"
#include "plugin/portable/FactoryData.h"
#include <cmath>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>
using namespace fcdsp;
int main (int, char** a)
{
    FILE* f = fopen (a[1], "wb"); const int N = 48000 * 3;
    // A test loop: kick, bass, hat noise and a soft tail, different left and right.
    std::vector<float> l (N), r (N); std::mt19937 g (7); std::uniform_real_distribution<float> u (-1, 1);
    for (int i = 0; i < N; i++) {
        const double t = i / 48000., b = std::fmod (t, .5), h = std::fmod (t, .125);
        const double k = .8 * std::exp (-b * 9) * std::sin (6.2832 * (50 * b + 6 * (1 - std::exp (-b * 40)))), s = .18 * std::sin (6.2832 * 110 * t) + .08 * std::sin (6.2832 * 331 * t);
        const double n = .25 * std::exp (-h * 60) * u (g), fade = t > 2.4 ? std::exp (-(t - 2.4) * 12) : 1;
        l[i] = (float)((k + s + n) * fade); r[i] = (float)((k * .9 + s * .6 - n * .7) * fade);
    }
    auto rows = fcmp::factory::factoryRows (); std::uniform_real_distribution<float> v01 (0, 1);
    for (int c = 0; c < (int)rows.size () + 140; c++) {           // every preset, then ten random settings per type
        RawParams p; p.budget = LookaheadBudget::ms5;
        if (c < (int)rows.size ()) { p.v = rows[c].values; p.modeSlot = resolveKey (rows[c].modeKey)->slot; }
        else { p.modeSlot = (uint8_t)((c - rows.size ()) % 14); for (size_t i = 0; i < kNumModeParams; i++) p.v[i] = toPlain ((Pid)i, v01 (g)); }
        Resolution res; resolve (*bySlot (p.modeSlot), p, res); BlockParams b; b.slot = p.modeSlot; b.eng = res.eng;
        auto e = std::make_unique<EngineHost> (); HostConfig h; h.budget = p.budget; h.quality = (Quality)(c % 3); h.maxBlock = 128; e->configure (h, b);
        std::vector<float> ol (N), orr (N);
        for (int i = 0; i < N; i += 128) { const float* in[2] = {&l[i], &r[i]}; float* o[2] = {&ol[i], &orr[i]}; ProcessIo io; io.in = in; io.numIn = 2; io.out = o; io.numOut = 2; io.n = std::min (128, N - i); e->process (io, b); }
        fwrite (ol.data (), 4, N, f); fwrite (orr.data (), 4, N, f);
        if (a[2]) printf ("%s\n", c < (int)rows.size () ? rows[c].name : bySlot (p.modeSlot)->desc->name.data ());
    }
    fclose (f);
}
