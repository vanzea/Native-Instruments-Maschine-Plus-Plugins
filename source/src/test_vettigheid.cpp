// Offline test of the Vettigheid engine.
//   test_vettigheid dump <seed> <density> <sync> <lock> <vary> <fill>   prints the 4-bar pattern as text, in
//                                                                 the format of the page's "Copy pattern"
//   test_vettigheid render <dir>                                        renders WAV files and prints statistics
#include "vettigheid_engine.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <string>
using namespace vettig;
static const char* names[NV] = {"hat", "ghost", "rim", "tick", "clap", "tom", "sub"};
static void dump (const Pattern& p) {
    for (int v = 0; v < NV; v++) {
        std::string l = (std::string (names[v]) + "      ").substr (0, 6) + "|";
        for (int s = 0; s < 64; s++) { double x = p.at (v, s / 16, s % 16); l += x != 0 ? (char)('0' + std::max (1, std::min (9, (int)std::floor (x * 9 + 0.5)))) : '.'; if (s % 16 == 15) l += "|"; }
        printf ("%s\n", l.c_str ());
    }
}
static void writeWav (const std::string& path, const std::vector<float>& l, int sr) {
    FILE* f = fopen (path.c_str (), "wb"); uint32_t n = (uint32_t)l.size (), bytes = n * 2, v32; uint16_t v16;
    fwrite ("RIFF", 1, 4, f); v32 = 36 + bytes; fwrite (&v32, 4, 1, f); fwrite ("WAVEfmt ", 1, 8, f); v32 = 16; fwrite (&v32, 4, 1, f); v16 = 1; fwrite (&v16, 2, 1, f); v16 = 1; fwrite (&v16, 2, 1, f);
    v32 = sr; fwrite (&v32, 4, 1, f); v32 = sr * 2; fwrite (&v32, 4, 1, f); v16 = 2; fwrite (&v16, 2, 1, f); v16 = 16; fwrite (&v16, 2, 1, f); fwrite ("data", 1, 4, f); fwrite (&bytes, 4, 1, f);
    for (uint32_t i = 0; i < n; i++) { float x = l[i] > 1 ? 1 : (l[i] < -1 ? -1 : l[i]); int16_t a = (int16_t)(x * 32767); fwrite (&a, 2, 1, f); }
    fclose (f);
}
// Plays "bars" bars at 122 BPM and returns how many of the 4-bar phrases differ from the one before.
static int run (const std::string& path, Params P, int bars, int* ops = nullptr, int* phrases = nullptr) {
    Engine e; e.setSampleRate (44100); e.p = P;
    const int block = 256; const double tempo = 122, pps = tempo / (60.0 * 44100);
    float bl[block], br[block]; std::vector<float> out; double ppq = 0; float peak = 0; bool nan = false;
    std::string prev, cur; int changed = 0, nph = 0, lastBar = -1;
    while (ppq < bars * 4.0) {
        e.process (bl, br, block, true, ppq, tempo);
        if (e.barCount != lastBar) {   // a new bar started: record its content
            lastBar = e.barCount;
            if ((lastBar & 3) == 0 && lastBar > 0) { if (!prev.empty () && cur != prev) changed++; if (!prev.empty ()) nph++; prev = cur; cur.clear (); }
            if ((lastBar & 3) < 2) for (int v = 0; v < NV; v++) for (int s = 0; s < 16; s++) cur += e.pat.at (v, lastBar & 3, s) != 0 ? 'x' : '.';   // call and answer only; the fill is left out
        }
        for (int i = 0; i < block; i++) { out.push_back (bl[i]); peak = std::max (peak, std::fabs (bl[i])); if (bl[i] != bl[i]) nan = true; }
        ppq += block * pps;
    }
    if (ops) *ops = e.pat.opsDone;
    if (phrases) *phrases = nph;
    if (!path.empty ()) { writeWav (path, out, 44100); printf ("%-30s peak %.3f %s\n", path.c_str (), peak, nan ? "NAN!" : ""); }
    return changed;
}
int main (int argc, char** argv) {
    if (argc >= 8 && std::string (argv[1]) == "dump") {
        Params P; P.seed = atoi (argv[2]); P.density = atof (argv[3]); P.sync = atof (argv[4]); P.lock = atof (argv[5]); P.vary = atof (argv[6]); P.fill = atof (argv[7]);
        Pattern p; p.generate (P); dump (p);
        if (argc >= 9) {   // "full": every value with full precision, for an exact comparison with the page
            for (int v = 0; v < NV; v++) { printf ("%s", names[v]); for (int s = 0; s < 64; s++) printf (" %.17g", p.at (v, s / 16, s % 16)); printf ("\n"); }
            printf ("pitch"); for (int s = 0; s < 64; s++) printf (" %.17g", p.subPitch (s / 16, s % 16)); printf ("\n");
            printf ("flam"); for (int s = 0; s < 64; s++) printf (" %.17g", p.hatFlam (s / 16, s % 16)); printf ("\n");
            printf ("tomNote"); for (int s = 0; s < 64; s++) printf (" %.17g", p.g.tomNote[s]); printf ("\n");
        }
        return 0;
    }
    std::string dir = argc > 2 ? argv[2] : ".";
    { Params P; P.evolve = 0; run (dir + "/vettig_seed2015.wav", P, 8); }
    { Params P; run (dir + "/vettig_evolve35.wav", P, 32); }
    { Params P; P.evolve = 1; P.density = 0.9; run (dir + "/vettig_evolve100.wav", P, 16); }
    for (float ev : {0.0f, 0.2f, 0.35f, 0.6f, 1.0f}) {
        Params P; P.evolve = ev; int ops, nph; int ch = run ("", P, 132, &ops, &nph);
        printf ("evolve %.2f: call/answer differs from the previous phrase in %d of %d phrases, %d operations in 132 bars\n", ev, ch, nph, ops);
    }
    { Params P; P.evolve = 0.6f; P.returnBars = 16; Engine e; e.setSampleRate (44100); e.p = P; float bl[256], br[256]; double ppq = 0; const double pps = 122 / (60.0 * 44100); int lastBar = -1; int same = 0, checks = 0;
      while (ppq < 68 * 4.0) { e.process (bl, br, 256, true, ppq, 122); if (e.barCount != lastBar) { lastBar = e.barCount; if (lastBar > 0 && lastBar % 16 == 0) { checks++; if (memcmp (&e.pat.g, &e.pat.seedGroove, sizeof (Groove)) == 0) same++; } } ppq += 256 * pps; }
      printf ("Return 16 with evolve 0.6: groove equals the seed's original at %d of %d sixteen-bar marks\n", same, checks); }
    return 0;
}
