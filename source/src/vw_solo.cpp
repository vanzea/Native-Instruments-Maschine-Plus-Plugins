// Renders Veldwerk to a WAV file with chosen knob settings, to judge single sound elements.
//   vw_solo <out.wav> <seconds> [key=value ...]
// keys: scene wind rain water life human space width mic(m) distance drift busy hiss tone gain seed sr
//       pad=<note>@<second>  (may be repeated)   every=<note>@<period s>  (repeats a pad)
#include "veldwerk_engine.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <chrono>
using namespace veldwerk;
int main (int argc, char** argv) {
    if (argc < 3) { printf ("usage: vw_solo out.wav seconds [key=value ...]\n"); return 1; }
    Params P; int sr = 48000; double seconds = atof (argv[2]);
    struct Pad { int note; double at; }; std::vector<Pad> pads;
    for (int i = 3; i < argc; i++) {
        std::string a = argv[i]; size_t e = a.find ('='); if (e == std::string::npos) continue;
        std::string k = a.substr (0, e), v = a.substr (e + 1); float f = (float)atof (v.c_str ());
        if (k == "scene") P.scene = (int)f; else if (k == "wind") P.wind = f; else if (k == "rain") P.rain = f; else if (k == "water") P.water = f;
        else if (k == "life") P.life = f; else if (k == "human") P.human = f; else if (k == "space") P.space = f; else if (k == "width") P.width = f;
        else if (k == "mic") P.mic = f; else if (k == "distance") P.distance = f; else if (k == "drift") P.drift = f; else if (k == "busy") P.busy = f;
        else if (k == "hiss") P.hiss = f; else if (k == "tone") P.tone = f; else if (k == "gain") P.gain = f; else if (k == "seed") P.seed = (int)f; else if (k == "sr") sr = (int)f;
        else if (k == "pad") { int n; double at; if (sscanf (v.c_str (), "%d@%lf", &n, &at) == 2) pads.push_back ({n, at}); }
        else if (k == "every") { int n; double per; if (sscanf (v.c_str (), "%d@%lf", &n, &per) == 2) for (double t = 0.5; t < seconds; t += per) pads.push_back ({n, t}); }
    }
    Engine* e = new Engine; e->setSampleRate (sr); e->p = P;
    const int block = 128; float bl[block], br[block]; std::vector<int16_t> out; out.reserve ((size_t)(seconds * sr * 2));
    long long total = (long long)(seconds * sr), pos = 0; double cpu = 0; float peak = 0; double sq = 0; bool nan = false;
    while (pos < total) {
        for (auto& p : pads) { long long at = (long long)(p.at * sr); if (at >= pos && at < pos + block) e->noteOn (p.note, .9f, (int)(at - pos)); }
        auto t0 = std::chrono::steady_clock::now ();
        e->process (bl, br, block, true);
        cpu += std::chrono::duration<double> (std::chrono::steady_clock::now () - t0).count ();
        for (int i = 0; i < block; i++) {
            float l = bl[i], r = br[i]; if (l != l || r != r) nan = true;
            peak = std::max (peak, std::max (std::fabs (l), std::fabs (r))); sq += l * l + r * r;
            l = l > 1 ? 1 : (l < -1 ? -1 : l); r = r > 1 ? 1 : (r < -1 ? -1 : r);
            out.push_back ((int16_t)(l * 32767)); out.push_back ((int16_t)(r * 32767));
        }
        pos += block;
    }
    FILE* f = fopen (argv[1], "wb"); uint32_t bytes = (uint32_t)out.size () * 2, v32; uint16_t v16;
    fwrite ("RIFF", 1, 4, f); v32 = 36 + bytes; fwrite (&v32, 4, 1, f); fwrite ("WAVEfmt ", 1, 8, f); v32 = 16; fwrite (&v32, 4, 1, f); v16 = 1; fwrite (&v16, 2, 1, f); v16 = 2; fwrite (&v16, 2, 1, f);
    v32 = sr; fwrite (&v32, 4, 1, f); v32 = sr * 4; fwrite (&v32, 4, 1, f); v16 = 4; fwrite (&v16, 2, 1, f); v16 = 16; fwrite (&v16, 2, 1, f); fwrite ("data", 1, 4, f); fwrite (&bytes, 4, 1, f);
    fwrite (out.data (), 2, out.size (), f); fclose (f);
    fprintf (stderr, "%-40s rms %6.1f dB  peak %6.1f dB  cpu %5.2f %%%s\n", argv[1], 10 * std::log10 (sq / (2.0 * total) + 1e-12), 20 * std::log10 (peak + 1e-9), 100 * cpu / seconds, nan ? "  NAN!" : "");
    delete e; return 0;
}
