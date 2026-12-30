// Runs the ORIGINAL Audrey II source code on a computer, as the reference for test_huiver.cpp.
//   reference_audrey <out.f32> <seconds> <11 knob positions 0..1> <switch 0/1>
// Halfway through, every knob jumps to 1 - 0.5 * its position. Build line: see test_huiver.cpp.
// SDRAM::allocate is replaced by plain memory; the loop below is that of FeedbackSynth_main.cpp and
// FeedbackSynthControls.cpp, with the knob positions coming from the command line.
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <functional>
#include <xmmintrin.h>
#include <daisysp.h>
#include "FeedbackSynthEngine.h"
#include "ParameterRegistry.h"
using namespace infrasonic; using namespace daisysp;
int main (int argc, char** argv) {
    if (argc < 15) return 1;
    _mm_setcsr (_mm_getcsr () | 0x8040);
    auto* e = new FeedbackSynth::Engine (); e->Init (48000); ParameterRegistry<int> p; p.Init (48000.f / 4); Limiter lim[2]; lim[0].Init (); lim[1].Init (); using namespace std::placeholders; using E = FeedbackSynth::Engine;
    p.Register (0, 40.0f, 16.0f, 72.0f, std::bind (&E::SetStringPitch, e, _1), 0.2f); p.Register (1, -60.0f, -60.0f, 12.0f, std::bind (&E::SetFeedbackGain, e, _1));
    p.Register (2, 0.001f, 0.001f, 0.1f, std::bind (&E::SetFeedbackDelay, e, _1), 1.0f, Mapping::EXP); p.Register (3, 18000.0f, 100.0f, 18000.0f, std::bind (&E::SetFeedbackLPFCutoff, e, _1), 0.05f, Mapping::LOG);
    p.Register (4, 250.0f, 10.0f, 4000.0f, std::bind (&E::SetFeedbackHPFCutoff, e, _1), 0.05f, Mapping::LOG); p.Register (5, 0.0f, 0.0f, 1.0f, std::bind (&E::SetReverbMix, e, _1));
    p.Register (6, 0.2f, 0.2f, 1.0f, std::bind (&E::SetReverbFeedback, e, _1)); p.Register (7, 0.0f, 0.0f, 1.0f, std::bind (&E::SetEchoDelaySendAmount, e, _1), 0.05f, Mapping::EXP);
    p.Register (8, 0.5f, 0.05f, 5.0f, std::bind (&E::SetEchoDelayTime, e, _1), 0.1f, Mapping::EXP); p.Register (9, 0.0f, 0.0f, 1.5f, std::bind (&E::SetEchoDelayFeedback, e, _1));
    p.Register (10, 0.5f, 0.0f, 1.0f, std::bind (&E::SetOutputLevel, e, _1), 0.05f, Mapping::EXP);
    FILE* f = fopen (argv[1], "wb"); const int blocks = (int)(atof (argv[2]) * 12000); const bool sw = atoi (argv[14]);
    for (int b = 0; b < blocks; b++) {
        for (int k = 0; k < 11; k++) { float n = (float)atof (argv[3 + k]); if (b >= blocks / 2) n = 1 - 0.5f * n; if (k == 6) n = ftension (n, -3.0f); if (k == 8) n *= sw ? 0.5f : 1.0f; p.UpdateNormalized (k, n); }
        p.Process (); float l[4], r[4]; for (int i = 0; i < 4; i++) e->Process (0, l[i], r[i]); lim[0].ProcessBlock (l, 4, 0.7f); lim[1].ProcessBlock (r, 4, 0.7f);
        for (int i = 0; i < 4; i++) { fwrite (l + i, 4, 1, f); fwrite (r + i, 4, 1, f); }
    }
    fclose (f); return 0;
}
