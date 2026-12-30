// Soak test of the Veldwerk engine: an hour of audio with knobs turned at random, scenes and seeds
// switched, pads hit, the transport stopped and started, and block sizes varied. Reports anything
// that is not a number, the highest peak, and how full the pool of grains got.
//   soak_veldwerk [minutes] [sample rate] [seed]
#include "veldwerk_engine.h"
#include <cstdio>
#include <cstdlib>
using namespace veldwerk;
int main (int argc, char** argv) {
    const double minutes = argc > 1 ? atof (argv[1]) : 60; const int sr = argc > 2 ? atoi (argv[2]) : 48000; Rng r; r.seed (argc > 3 ? atoi (argv[3]) : 7);
    Engine* e = new Engine; e->setSampleRate (sr);
    static float bl[4096], br[4096]; long long total = (long long)(minutes * 60 * sr), pos = 0, bad = 0, next = 0; float peak = 0; int maxGrains = 0, maxVoices = 0, scenes = 0, pads = 0; bool playing = true; double sq = 0;
    while (pos < total) {
        if (pos >= next) {   // every 0.2 .. 8 s: change something
            next = pos + (long long)(r.R (.2f, 8.f) * sr);
            switch (r.RI (0, 13)) {
            case 0: e->p.scene = r.RI (0, kScenes - 1); scenes++; break;
            case 1: e->p.wind = r.uni (); break; case 2: e->p.rain = r.uni (); break; case 3: e->p.water = r.uni (); break;
            case 4: e->p.life = r.uni (); break; case 5: e->p.human = r.uni (); break; case 6: e->p.space = r.uni (); break;
            case 7: e->p.mic = .02f * std::pow (100.f, r.uni ()); e->p.distance = r.uni (); break;
            case 8: e->p.busy = r.uni (); e->p.drift = r.uni (); break;
            case 9: e->p.hiss = r.uni (); e->p.tone = r.uni (); e->p.width = r.uni (); e->p.gain = r.R (.2f, 1.f); break;
            case 10: e->p.seed = r.RI (1, 128); break;
            case 11: e->p.transport = r.uni () < .3f; playing = r.uni () < .7f; break;
            default: for (int k = r.RI (1, 4); k > 0; k--) { e->noteOn (r.RI (36, 43), r.uni (), r.RI (0, 63)); pads++; } break;
            }
        }
        const int n = r.RI (1, 4) == 1 ? r.RI (1, 4096) : 128;
        e->process (bl, br, n, playing);
        for (int i = 0; i < n; i++) {
            if (!(bl[i] == bl[i]) || !(br[i] == br[i]) || std::fabs (bl[i]) > 1.0001f || std::fabs (br[i]) > 1.0001f) bad++;
            peak = std::max (peak, std::max (std::fabs (bl[i]), std::fabs (br[i]))); sq += bl[i] * bl[i];
        }
        maxGrains = std::max (maxGrains, e->activeTicks ()); maxVoices = std::max (maxVoices, e->activeVoices ());
        pos += n;
    }
    printf ("%.0f min at %d Hz: bad samples %lld, peak %.3f, rms %.1f dB, most grains at once %d of 256, most voices %d, scene changes %d, pads %d, events %d\n",
            minutes, sr, bad, peak, 10 * std::log10 (sq / pos + 1e-12), maxGrains, maxVoices, scenes, pads, e->eventsFired);
    delete e; return bad ? 1 : 0;
}
