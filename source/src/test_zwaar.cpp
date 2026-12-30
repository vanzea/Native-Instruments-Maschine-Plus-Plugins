// Offline test of the Zwaar engine: plays a short bass line and single notes at several settings,
// writes WAV files and prints peak levels.
#include "zwaar_engine.h"
#include <cstdio>
#include <vector>
#include <string>
using namespace zwaar;
static void writeWav (const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sr) {
    FILE* f = fopen (path.c_str (), "wb"); uint32_t n = (uint32_t)l.size (), bytes = n * 4;
    auto w32 = [&] (uint32_t v) { fwrite (&v, 4, 1, f); }; auto w16 = [&] (uint16_t v) { fwrite (&v, 2, 1, f); };
    fwrite ("RIFF", 1, 4, f); w32 (36 + bytes); fwrite ("WAVEfmt ", 1, 8, f); w32 (16); w16 (1); w16 (2); w32 (sr); w32 (sr * 4); w16 (4); w16 (16);
    fwrite ("data", 1, 4, f); w32 (bytes);
    for (uint32_t i = 0; i < n; i++) { auto c = [] (float x) { x = x > 1 ? 1 : (x < -1 ? -1 : x); return (int16_t)(x * 32767); }; int16_t a = c (l[i]), b = c (r[i]); fwrite (&a, 2, 1, f); fwrite (&b, 2, 1, f); }
    fclose (f);
}
struct Note { double start, len; int note; float vel; };
static void render (const std::string& path, Params p, const std::vector<Note>& notes, double seconds, int sr = 44100) {
    Engine e; e.setSampleRate (sr); e.p = p;
    const int block = 256; std::vector<float> L, R; float bl[block], br[block]; float peak = 0; bool nan = false;
    long long pos = 0, total = (long long)(seconds * sr);
    while (pos < total) {
        for (auto& nt : notes) {
            long long a = (long long)(nt.start * sr), b = (long long)((nt.start + nt.len) * sr);
            if (a >= pos && a < pos + block) e.noteOn (nt.note, nt.vel, (int)(a - pos));
            if (b >= pos && b < pos + block) e.noteOff (nt.note, (int)(b - pos));
        }
        e.process (bl, br, block);
        for (int i = 0; i < block; i++) { L.push_back (bl[i]); R.push_back (br[i]); peak = std::max (peak, std::max (std::fabs (bl[i]), std::fabs (br[i]))); if (bl[i] != bl[i]) nan = true; }
        pos += block;
    }
    printf ("%-28s peak %.3f %s\n", path.c_str (), peak, nan ? "NAN!" : "");
    writeWav (path, L, R, sr);
}
int main (int argc, char** argv) {
    std::string dir = argc > 1 ? argv[1] : ".";
    // a slow line around D1 (MIDI 26) with overlapping notes, so the glide is heard
    std::vector<Note> line = {{0.0, 1.4, 26, 0.9f}, {1.3, 0.7, 29, 0.8f}, {2.0, 1.2, 24, 0.9f}, {3.3, 0.5, 26, 1.0f}, {3.85, 0.3, 38, 0.8f}, {4.2, 1.6, 26, 0.9f}, {6.0, 1.5, 21, 1.0f}};
    Params d; render (dir + "/zw_default.wav", d, line, 8.5);
    Params a = d; a.dirt = 1.0f; a.growl = 0.7f; a.bite = 0.8f; render (dir + "/zw_max_dirt.wav", a, line, 8.5);
    Params b = d; b.dirt = 0.25f; b.growl = 0.3f; b.weight = 1.0f; render (dir + "/zw_dark.wav", b, line, 8.5);
    Params c = d; c.crush = 0.6f; c.motion = 0.9f; c.detune = 0.8f; render (dir + "/zw_crush_motion.wav", c, line, 8.5);
    // single held notes for tuning and spectrum measurements
    for (int note : {20, 21, 26, 33, 38}) { Params s; s.motion = 0; render (dir + "/zw_note" + std::to_string (note) + ".wav", s, {{0.1, 2.5, note, 0.9f}}, 3.0); }
    { Params s; s.motion = 0; s.weight = 0; render (dir + "/zw_nosub.wav", s, {{0.1, 2.5, 26, 0.9f}}, 3.0); }
    for (float dv : {0.0f, 0.3f, 0.6f, 1.0f}) { Params s; s.motion = 0; s.weight = 0; s.dirt = dv; render (dir + "/zw_dirt" + std::to_string ((int)(dv * 100)) + ".wav", s, {{0.1, 2.5, 26, 0.9f}}, 3.0); }
    for (int note : {26, 33, 38, 45}) for (float so : {0.0f, 0.6f, 1.0f}) { Params s; s.motion = 0; s.subOct = so; render (dir + "/zw_so" + std::to_string (note) + "_" + std::to_string ((int)(so * 100)) + ".wav", s, {{0.1, 2.5, note, 0.9f}}, 3.0); }
    { Params s; render (dir + "/zw_96k.wav", s, line, 8.5, 96000); }
    { Params s; s.weight = 1; s.dirt = 1; s.growl = 1; s.bite = 1; s.reso = 1; s.tone = 1; s.volume = 1; render (dir + "/zw_everything_up.wav", s, line, 8.5); }
    return 0;
}
