// Gerommel - what stands between the engine and the plug-in (header only)
//
// gerommel_engine.h makes the sound, one sample at a time, and is exactly the engine of the browser page.
// It doesn't know about notes, tempo or transport. This file does:
//   - it keeps the notes of a block and strikes the kick on the exact sample
//   - it works out where in the beat every sample is, for the ducking and the repeats
//   - it plays a kick on every beat when Kick Seq is on
#pragma once
#include "gerommel_engine.h"

namespace gerommel {
class Player {
public:
    Engine e;
    void setSampleRate (double r) { sr = r > 1000 ? std::min (r, 192000.0) : 48000; e.setSampleRate (sr); n = 0; expected = -1e9; lastBeat = -1; }      // allocates memory: not on the audio thread
    // A kick drum rings out by itself, so the end of a note isn't needed.
    void noteOn (int note, double vel, int at) { if (n < kMax) q[n++] = {std::max (0, at), note, vel}; }
    void process (float* L, float* R, int frames, bool playing, double ppq, double tempo) {
        if (!(tempo >= 20 && tempo <= 400)) tempo = 120;
        const double beat = 60 / tempo * sr, per = 1 / beat;
        // Duck By = Beat needs a running transport. Without one the rumble ducks at every kick.
        const bool follow = !playing || e.p[pDuckBy] > .5, seq = playing && e.p[pSeq] > .5;
        if (!playing || std::fabs (ppq - expected) > .01) lastBeat = -1;      // the host stopped, looped or jumped
        for (int i = 0; i < frames; i++) {
            const double at = ppq + i * per, whole = std::floor (at + 1e-6), phase = playing ? std::max (0.0, at - whole) : 0;
            double hit = 0; int note = 60;
            // a beat starts on the first sample at or after it
            if (seq && at > -1e-6 && whole != lastBeat && at - whole < per) hit = 1;
            if (playing) lastBeat = at - whole < per ? whole : lastBeat;
            for (int k = 0; k < n; k++) if (q[k].at == i || (i == frames - 1 && q[k].at > i)) { if (q[k].vel >= hit) { hit = q[k].vel; note = q[k].note; } }      // two at once: the loudest
            double l, r; e.next (0, 0, hit, note, phase, beat, follow, false, false, l, r);
            L[i] = (float)l; R[i] = (float)r;
        }
        n = 0; expected = playing ? ppq + frames * per : -1e9;
    }
private:
    struct Note { int at, note; double vel; }; static const int kMax = 128;
    Note q[kMax]; int n = 0; double sr = 48000, expected = -1e9, lastBeat = -1;
};
} // namespace gerommel
