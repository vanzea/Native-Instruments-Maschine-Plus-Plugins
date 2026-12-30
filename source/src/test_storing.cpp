// Offline test: renders the engine to WAV files and prints pattern evolution stats.
#include "storing_engine.h"
#include <cstdio>
#include <vector>
#include <string>
using namespace storing;
static void writeWav (const char* path, const std::vector<float>& l, const std::vector<float>& r, int sr) {
    FILE* f = fopen (path, "wb"); uint32_t n = (uint32_t)l.size (), bytes = n * 4;
    auto w32 = [&] (uint32_t v) { fwrite (&v, 4, 1, f); }; auto w16 = [&] (uint16_t v) { fwrite (&v, 2, 1, f); };
    fwrite ("RIFF", 1, 4, f); w32 (36 + bytes); fwrite ("WAVEfmt ", 1, 8, f); w32 (16); w16 (1); w16 (2); w32 (sr); w32 (sr * 4); w16 (4); w16 (16);
    fwrite ("data", 1, 4, f); w32 (bytes);
    for (uint32_t i = 0; i < n; i++) { auto c = [] (float x) { x = x > 1 ? 1 : (x < -1 ? -1 : x); return (int16_t)(x * 32767); }; int16_t a = c (l[i]), b = c (r[i]); fwrite (&a, 2, 1, f); fwrite (&b, 2, 1, f); }
    fclose (f);
}
static void printPattern (Generator& g) {
    static const char* nm[NV] = {"tick ", "crack", "hiss ", "bits ", "skip ", "plug ", "data ", "zip  "};
    for (int v = 0; v < NV; v++) { printf ("  %s ", nm[v]); for (int s = 0; s < kSteps; s++) { if (s == 16) printf (" | "); float p = g.pat[v][s]; putchar (p <= 0 ? '.' : (p < 0.5f ? 'o' : 'X')); } printf ("\n"); }
}
int main (int argc, char** argv) {
    const int sr = 44100, block = 256; const double tempo = 124.0;
    struct Case { const char* name; int style; float d, c, e, ch, f, sw, bal; int bars; bool loop4; } cases[] = {
        {"st_grid_default", 0, 0.5f, 0.4f, 0.35f, 0.15f, 0.4f, 0.0f, 0.5f, 16, true},
        {"st_broken_busy", 1, 0.75f, 0.8f, 0.6f, 0.3f, 0.7f, 0.35f, 0.5f, 16, false},
        {"st_sparse", 2, 0.3f, 0.3f, 0.2f, 0.05f, 0.3f, 0.2f, 0.3f, 8, true},
        {"st_swarm", 3, 0.6f, 0.9f, 0.5f, 0.25f, 0.2f, 0.0f, 0.85f, 16, true},
        {"st_frozen", 0, 0.5f, 0.4f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f, 8, true},
    };
    for (auto& cs : cases) {
        Engine e; e.setSampleRate (sr);
        e.m.style = cs.style; e.m.density = cs.d; e.m.complexity = cs.c; e.m.evolve = cs.e; e.m.chaos = cs.ch; e.m.fill = cs.f; e.m.swing = cs.sw; e.m.balance = cs.bal;
        std::vector<float> L, R; float bl[block], br[block];
        double ppq = 0; const double pps = tempo / (60.0 * sr); const double total = cs.bars * 4.0;
        double played = 0; float peak = 0; int changedCells = 0; float prev[NV][kSteps]; bool havePrev = false; int lastBar = -1;
        printf ("== %s (style %d)\n", cs.name, cs.style);
        while (played < total) {
            e.process (bl, br, block, true, ppq, tempo);
            for (int i = 0; i < block; i++) { L.push_back (bl[i]); R.push_back (br[i]); peak = std::max (peak, std::max (std::fabs (bl[i]), std::fabs (br[i]))); }
            ppq += block * pps; played += block * pps;
            if (cs.loop4 && ppq >= 16.0) ppq -= 16.0;   // host loops a 4-bar pattern like Maschine does
            int bar = (int)(played / 4.0);
            if (bar != lastBar) {
                if (havePrev) { int ch = 0; for (int v = 0; v < NV; v++) for (int s = 0; s < kSteps; s++) if ((prev[v][s] > 0) != (e.gen.pat[v][s] > 0)) ch++; changedCells += ch; }
                memcpy (prev, e.gen.pat, sizeof (prev)); havePrev = true;
                if (bar == 0 || bar == cs.bars - 1) { printf (" bar %d (generator bar %d)\n", bar, e.gen.barCount); printPattern (e.gen); }
                lastBar = bar;
            }
        }
        printf (" peak %.3f, cells changed over %d bars: %d, generator bars: %d\n", peak, cs.bars, changedCells, e.gen.barCount);
        writeWav ((std::string (argc > 1 ? argv[1] : ".") + "/" + cs.name + ".wav").c_str (), L, R, sr);
    }
    // macro sweep: density 0 -> 1 over 16 bars
    { Engine e; e.setSampleRate (sr); std::vector<float> L, R; float bl[block], br[block]; double ppq = 0; const double pps = tempo / (60.0 * sr);
      while (ppq < 64.0) { e.m.density = (float)(ppq / 64.0); e.m.complexity = (float)(ppq / 64.0) * 0.8f; e.process (bl, br, block, true, ppq, tempo); for (int i = 0; i < block; i++) { L.push_back (bl[i]); R.push_back (br[i]); } ppq += block * pps;
        if (std::fmod (ppq, 16.0) < block * pps) { int hits = 0; for (int v = 0; v < NV; v++) for (int s = 0; s < kSteps; s++) hits += e.gen.pat[v][s] > 0; printf ("sweep ppq %.0f density %.2f hits %d\n", ppq, e.m.density, hits); } }
      writeWav ((std::string (argc > 1 ? argv[1] : ".") + "/st_sweep.wav").c_str (), L, R, sr); }
    // each voice solo
    { Engine e; e.setSampleRate (sr); std::vector<float> L, R; float bl[block], br[block]; e.m.evolve = 0;
      for (int v = 0; v < NV; v++) { e.noteOn (36 + v, 0.9f, 0); for (int b = 0; b < 86; b++) { e.process (bl, br, block, false, 0, tempo); for (int i = 0; i < block; i++) { L.push_back (bl[i]); R.push_back (br[i]); } } }
      writeWav ((std::string (argc > 1 ? argv[1] : ".") + "/st_voices.wav").c_str (), L, R, sr); }
    return 0;
}
