// Offline test of the Veldwerk engine: renders every scene, prints levels, stereo correlation,
// spectrum and CPU time, and writes WAV files.
//   test_veldwerk <dir> [seconds]
#include "veldwerk_engine.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <string>
#include <chrono>
using namespace veldwerk;
static void writeWav (const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sr) {
    FILE* f = fopen (path.c_str (), "wb"); uint32_t n = (uint32_t)l.size (), bytes = n * 4, v32; uint16_t v16;
    fwrite ("RIFF", 1, 4, f); v32 = 36 + bytes; fwrite (&v32, 4, 1, f); fwrite ("WAVEfmt ", 1, 8, f); v32 = 16; fwrite (&v32, 4, 1, f); v16 = 1; fwrite (&v16, 2, 1, f); v16 = 2; fwrite (&v16, 2, 1, f);
    v32 = sr; fwrite (&v32, 4, 1, f); v32 = sr * 4; fwrite (&v32, 4, 1, f); v16 = 4; fwrite (&v16, 2, 1, f); v16 = 16; fwrite (&v16, 2, 1, f); fwrite ("data", 1, 4, f); fwrite (&bytes, 4, 1, f);
    for (uint32_t i = 0; i < n; i++) { auto c = [] (float x) { x = x > 1 ? 1 : (x < -1 ? -1 : x); return (int16_t)(x * 32767); }; int16_t a = c (l[i]), b = c (r[i]); fwrite (&a, 2, 1, f); fwrite (&b, 2, 1, f); }
    fclose (f);
}
struct Stats { double rmsL, rmsR, peak, corr; int events, maxVoices, maxTicks; double cpu; bool nan; };
static Stats render (const std::string& path, Params P, double seconds, int sr = 48000, std::vector<int> pads = {}) {
    Engine* e = new Engine; e->setSampleRate (sr); e->p = P;
    const int block = 128; std::vector<float> L, R; float bl[block], br[block];
    long long total = (long long)(seconds * sr), pos = 0; Stats s {0, 0, 0, 0, 0, 0, 0, 0, false};
    double sl = 0, srr = 0, slr = 0; double cpu = 0;
    while (pos < total) {
        for (size_t k = 0; k < pads.size (); k++) if ((long long)(2.0 * sr + k * 3.0 * sr) / block == pos / block) e->noteOn (36 + pads[k], .9f, 0);
        auto a = std::chrono::steady_clock::now ();
        e->process (bl, br, block, true);
        cpu += std::chrono::duration<double> (std::chrono::steady_clock::now () - a).count ();
        for (int i = 0; i < block; i++) {
            L.push_back (bl[i]); R.push_back (br[i]);
            if (pos + i > sr) { sl += bl[i] * bl[i]; srr += br[i] * br[i]; slr += bl[i] * br[i]; }
            s.peak = std::max (s.peak, (double)std::max (std::fabs (bl[i]), std::fabs (br[i])));
            if (bl[i] != bl[i] || br[i] != br[i]) s.nan = true;
        }
        s.maxVoices = std::max (s.maxVoices, e->activeVoices ()); s.maxTicks = std::max (s.maxTicks, e->activeTicks ());
        pos += block;
    }
    const double n = (double)(total - sr);
    s.rmsL = std::sqrt (sl / n); s.rmsR = std::sqrt (srr / n); s.corr = slr / std::sqrt (sl * srr + 1e-20); s.events = e->eventsFired; s.cpu = cpu / seconds;
    if (!path.empty ()) writeWav (path, L, R, sr);
    delete e; return s;
}
static void show (const char* name, const Stats& s) {
    printf ("%-26s rms L %5.1f dB R %5.1f dB  peak %5.1f dB  L/R corr %+.2f  events %3d  max voices %2d ticks %3d  cpu %.2f %% of real time%s\n", name,
            20 * std::log10 (s.rmsL + 1e-9), 20 * std::log10 (s.rmsR + 1e-9), 20 * std::log10 (s.peak + 1e-9), s.corr, s.events, s.maxVoices, s.maxTicks, 100 * s.cpu, s.nan ? "  NAN!" : "");
}
int main (int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : ".";
    double secs = argc > 2 ? atof (argv[2]) : 60;
    for (int sc = 0; sc < kScenes; sc++) { Params P; P.scene = sc; Stats s = render (dir + "/vw_" + kScene[sc].name + ".wav", P, secs); show (kScene[sc].name, s); }
    { Params P; P.scene = 0; P.wind = 1; P.rain = 1; P.water = 1; P.life = 1; P.human = 1; P.space = 1; P.gain = 1; P.hiss = 1; show ("everything at 100 %", render (dir + "/vw_max.wav", P, 30)); }
    { Params P; P.scene = 1; P.width = 0; show ("Rain, width 0 (mono)", render ("", P, 20)); }
    { Params P; P.scene = 2; P.drift = 1; show ("Pond, drift 100", render ("", P, 60)); }
    { Params P; P.scene = 3; P.tone = 0; show ("Beach, tone 0", render ("", P, 20)); }
    { Params P; P.scene = 3; P.tone = 1; show ("Beach, tone 100", render ("", P, 20)); }
    { Params P; P.scene = 0; P.wind = 0; P.rain = 0; P.water = 0; P.life = 0; P.human = 0; P.hiss = 0; show ("everything at 0", render ("", P, 20)); }
    { Params P; P.scene = 0; P.wind = 0; P.rain = 0; P.water = 0; P.life = 0; P.human = 0; P.hiss = 0;
      show ("pads 36-43, scene silent", render (dir + "/vw_pads.wav", P, 30, 48000, {0, 1, 2, 3, 4, 5, 6, 7})); }
    for (int sc = 0; sc < kScenes; sc++) {   // the heaviest case of every scene: all amounts and Busy at 100 %
        Params P; P.scene = sc; P.wind = 1; P.rain = 1; P.water = 1; P.life = 1; P.human = 1; P.space = 1; P.busy = 1; P.hiss = 1;
        show ((std::string (kScene[sc].name) + ", all at 100 %").c_str (), render ("", P, 40));
    }
    { Params P; P.scene = 5; P.distance = 0; P.mic = .02f; show ("City, distance x0.1, mic 2 cm", render ("", P, 30)); }
    { Params P; P.scene = 5; P.distance = 1; P.mic = 2.f; show ("City, distance x10, mic 2 m", render ("", P, 30)); }
    { Params P; P.scene = 2; P.distance = 0; P.busy = 1; show ("Pond, distance x0.1, busy 100", render ("", P, 30)); }
    { Params P; P.scene = 0; P.distance = 1; P.busy = 0; show ("Forest, distance x10, busy 0", render ("", P, 30)); }
    { Params P; P.scene = 5; show ("City at 44.1 kHz", render ("", P, 20, 44100)); }
    { Params P; P.scene = 1; show ("Rain at 88.2 kHz", render ("", P, 20, 88200)); }
    { Params P; P.scene = 3; show ("Beach at 22.05 kHz", render ("", P, 20, 22050)); }
    { Params P; P.scene = 4; show ("Polder at 96 kHz", render ("", P, 20, 96000)); }
    return 0;
}
