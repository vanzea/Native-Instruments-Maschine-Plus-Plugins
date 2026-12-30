// Statistics of the pattern logic: syncopation vs target, polymeter use, repetition inside a phrase.
#include "engine.h"
#include "lood_engine.h"
#include <cstdio>
template <class E, class T> static void run (const char* name, int NVv, int nstyles) {
    printf ("%s\n", name);
    for (float c : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        double sy = 0, poly = 0, acc = 0, hits = 0; int n = 0;
        for (int seed = 1; seed <= 40; seed++) for (int st = 0; st < nstyles; st++) {
            E e; e.setSampleRate (44100); e.m.seed = seed; e.m.style = st; e.m.complexity = c; e.gen.regenerate (e.m);
            sy += e.gen.mainSync (0); n++;
            for (int v = 0; v < NVv; v++) { if (e.gen.cyc[v] != 16) poly++; if (e.gen.accPer[v]) acc++; for (int s = 0; s < 16; s++) hits += e.gen.pat[v][s] > 0; }
        }
        E e; printf ("  complex %.2f: syncopation of main voices %.2f (target %.2f), polymetric voices per kit %.2f, accent cycles %.2f, hits per bar %.1f\n", c, sy / n, e.gen.syncTarget ((e.m.complexity = c, e.m)), poly / n, acc / n, hits / n);
    }
    // repetition: over 64 bars, how many bars are identical to the bar 4 bars earlier, and ops per phrase
    for (float ev : {0.0f, 0.35f, 0.7f, 1.0f}) {
        E e; e.setSampleRate (44100); e.m.evolve = ev; e.m.chaos = 0; e.gen.regenerate (e.m);
        int changedPhrases = 0; float prev[16][32]; memcpy (prev, e.gen.pat, sizeof (float) * NVv * 32);
        for (int bar = 1; bar <= 64; bar++) { e.gen.evolveBar (e.m); if ((bar & 3) == 0) { if (memcmp (prev, e.gen.pat, sizeof (float) * NVv * 32)) changedPhrases++; memcpy (prev, e.gen.pat, sizeof (float) * NVv * 32); } }
        printf ("  evolve %.2f: %d of 16 phrases differ from the one before, %d operations in 64 bars\n", ev, changedPhrases, e.gen.opsDone);
    }
}
int main () { run<slagwerk::Engine, int> ("Slagwerk", slagwerk::NV, 4); run<lood::Engine, int> ("Lood", lood::NV, 4); return 0; }
