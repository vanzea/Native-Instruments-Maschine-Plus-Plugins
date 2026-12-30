// Processor load of the Veldwerk engine: renders each case several times and reports the fastest run
// (other programs on the machine can only make a run slower).   bench_veldwerk [seconds] [repeats]
#include "veldwerk_engine.h"
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <algorithm>
using namespace veldwerk;
static double run (Params P, double seconds, int sr) {
    Engine* e = new Engine; e->setSampleRate (sr); e->p = P;
    const int block = 128; float bl[block], br[block]; long long total = (long long)(seconds * sr);
    for (long long pos = 0; pos < sr; pos += block) e->process (bl, br, block, true);        // let it start up
    auto a = std::chrono::steady_clock::now ();
    for (long long pos = 0; pos < total; pos += block) e->process (bl, br, block, true);
    double t = std::chrono::duration<double> (std::chrono::steady_clock::now () - a).count ();
    delete e; return 100.0 * t / seconds;
}
static void bench (const char* name, Params P, double secs, int reps, int sr = 48000) {
    double best = 1e9; for (int i = 0; i < reps; i++) { P.seed = 1 + i; best = std::min (best, run (P, secs, sr)); }
    printf ("%-34s %5.2f %%\n", name, best);
}
int main (int argc, char** argv) {
    double secs = argc > 1 ? atof (argv[1]) : 20; int reps = argc > 2 ? atoi (argv[2]) : 5;
    for (int sc = 0; sc < kScenes; sc++) { Params P; P.scene = sc; bench (kScene[sc].name, P, secs, reps); }
    for (int sc = 0; sc < kScenes; sc++) {
        Params P; P.scene = sc; P.wind = 1; P.rain = 1; P.water = 1; P.life = 1; P.human = 1; P.space = 1; P.busy = 1; P.hiss = 1;
        char nm[64]; snprintf (nm, sizeof nm, "%s, all at 100 %%", kScene[sc].name); bench (nm, P, secs, reps);
    }
    { Params P; P.scene = 2; P.wind = 0; P.rain = 0; P.water = 0; P.life = 0; P.human = 0; P.hiss = 0; bench ("Pond, everything at 0", P, secs, reps);
      P.rain = 1; bench ("Pond, only rain 100", P, secs, reps); P.rain = 0; P.water = 1; bench ("Pond, only water 100", P, secs, reps);
      P.water = 0; P.life = 1; bench ("Pond, only wildlife 100", P, secs, reps); P.life = 0; P.wind = 1; bench ("Pond, only wind 100", P, secs, reps);
      P.wind = 0; P.human = 1; P.busy = 1; bench ("Pond, only human 100, busy 100", P, secs, reps); }
    { Params P; P.scene = 4; bench ("Polder at 96 kHz", P, secs, reps, 96000); }
    return 0;
}
