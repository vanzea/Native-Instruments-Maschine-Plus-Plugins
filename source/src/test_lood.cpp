#include "lood_engine.h"
#include <cstdio>
#include <vector>
#include <string>
using namespace lood;
static void writeWav (const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sr) {
    FILE* f = fopen (path.c_str (), "wb"); uint32_t n = (uint32_t)l.size (), bytes = n * 4, v32; uint16_t v16;
    fwrite ("RIFF", 1, 4, f); v32 = 36 + bytes; fwrite (&v32, 4, 1, f); fwrite ("WAVEfmt ", 1, 8, f); v32 = 16; fwrite (&v32, 4, 1, f); v16 = 1; fwrite (&v16, 2, 1, f); v16 = 2; fwrite (&v16, 2, 1, f);
    v32 = sr; fwrite (&v32, 4, 1, f); v32 = sr * 4; fwrite (&v32, 4, 1, f); v16 = 4; fwrite (&v16, 2, 1, f); v16 = 16; fwrite (&v16, 2, 1, f); fwrite ("data", 1, 4, f); fwrite (&bytes, 4, 1, f);
    for (uint32_t i = 0; i < n; i++) { auto c = [] (float x) { x = x > 1 ? 1 : (x < -1 ? -1 : x); return (int16_t)(x * 32767); }; int16_t a = c (l[i]), b = c (r[i]); fwrite (&a, 2, 1, f); fwrite (&b, 2, 1, f); }
    fclose (f);
}
static void printPattern (Generator& g) {
    static const char* nm[NV] = {"sine ", "snare", "sub  ", "growl", "hat  ", "clank", "boom ", "swell"};
    for (int v = 0; v < NV; v++) { printf ("  %s ", nm[v]); for (int s = 0; s < kSteps; s++) { if (s == 16) printf (" | "); float p = g.pat[v][s]; if (p <= 0) putchar ('.'); else if (v == SUB || v == GROWL) { int pc = g.pitch[v][s]; putchar (pc == 0 ? 'R' : (pc < 0 ? '-' : (pc >= 10 ? (pc == 12 ? 'O' : 'T') : '0' + pc))); } else putchar (p < 0.5f ? 'o' : 'X'); } printf ("\n"); }
}
int main (int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : ".";
    const int sr = 44100, block = 256; const double tempo = 78.0;
    struct Case { const char* name; int style; float d, c, e, ch, f, bal, drive; int bars; } cases[] = {
        {"lood_half_default", 0, 0.5f, 0.4f, 0.35f, 0.15f, 0.4f, 0.5f, 0.55f, 16},
        {"lood_broken_heavy", 1, 0.7f, 0.7f, 0.5f, 0.2f, 0.6f, 0.7f, 0.8f, 16},
        {"lood_lurch", 2, 0.55f, 0.5f, 0.4f, 0.15f, 0.5f, 0.5f, 0.6f, 8},
        {"lood_sparse", 3, 0.35f, 0.3f, 0.3f, 0.1f, 0.3f, 0.6f, 0.4f, 8},
    };
    for (auto& cs : cases) {
        Engine e; e.setSampleRate (sr);
        e.m.style = cs.style; e.m.density = cs.d; e.m.complexity = cs.c; e.m.evolve = cs.e; e.m.chaos = cs.ch; e.m.fill = cs.f; e.m.balance = cs.bal; e.m.drive = cs.drive;
        std::vector<float> L, R; float bl[block], br[block]; double ppq = 0, played = 0; const double pps = tempo / (60.0 * sr); float peak = 0; bool nan = false;
        printf ("== %s\n", cs.name); bool first = true;
        while (played < cs.bars * 4.0) {
            e.process (bl, br, block, true, ppq, tempo);
            if (first) { printPattern (e.gen); first = false; }
            for (int i = 0; i < block; i++) { L.push_back (bl[i]); R.push_back (br[i]); peak = std::max (peak, std::fabs (bl[i])); if (bl[i] != bl[i]) nan = true; }
            ppq += block * pps; played += block * pps; if (ppq >= 16.0) ppq -= 16.0;
        }
        printf (" after %d bars:\n", e.gen.barCount); printPattern (e.gen);
        printf (" peak %.3f %s\n", peak, nan ? "NAN!" : "");
        writeWav (dir + "/" + cs.name + ".wav", L, R, sr);
    }
    { Engine e; e.setSampleRate (sr); std::vector<float> L, R; float bl[block], br[block];
      for (int v = 0; v < NV; v++) { e.noteOn (36 + v, 0.9f, 0); for (int b = 0; b < 344; b++) { e.process (bl, br, block, false, 0, tempo); for (int i = 0; i < block; i++) { L.push_back (bl[i]); R.push_back (br[i]); } } }
      writeWav (dir + "/lood_voices.wav", L, R, sr); }
    return 0;
}
