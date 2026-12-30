// Stereo reverb of Huiver: an eight-delay-line feedback network with slowly wandering delay times.
//
// LICENCE: this one file is LGPL-2.1, unlike the rest of the package (text: licences/LGPL-2.1.txt).
//   Copyright (c) 1999, 2005 Sean Costello, Istvan Varga (Csound "reverbsc")
//   Copyright (c) Paul Batchelor (port to Soundpipe), 2023 Electrosmith, Corp. (port to DaisySP)
// Changed in December 2026 for Huiver: put into one header, namespace and names changed, buffers sized
// for the sample rate, comments. The calculation is unchanged, down to where it uses double precision.
// Everything needed to rebuild Huiver with a modified version of this file is in source/.
#pragma once
#include <cmath>
#include <cstdint>
#include <vector>

namespace huiver {

class Reverb {
public:
    void init (float sampleRate) {
        sr = sampleRate; prevLp = 0; damp = 1;
        for (int n = 0; n < 8; n++) {
            Line& d = lines[n];
            float len = kP[n][0]; len += kP[n][1] * 1.f * 1.125;      // longest delay this line can reach
            d.size = (int)(len * sr + 16.5);
            d.buf.assign (d.size, 0.f);
            d.seed = (int)(kP[n][3] + 0.5); d.write = 0; d.filter = 0;
            float pos = (float)d.seed * kP[n][1] / 32768;
            pos = kP[n][0] + pos * 1.f;
            pos = (float)d.size - pos * sr;
            d.read = (int)pos;
            pos = (pos - (float)d.read) * (float)kScale;
            d.frac = (int)(pos + 0.5);
            nextSegment (d, n);
        }
    }
    void setFeedback (float f) { feedback = f; }   // 0..1; at 1 the tail never ends
    void setLowpass (float hz) { lpFreq = hz; }

    void process (float in1, float in2, float& out1, float& out2) {
        if (lpFreq != prevLp) {
            prevLp = lpFreq;
            damp = 2.0f - cosf (prevLp * (2.0f * (float)3.14159265358979323846) / sr);
            damp = damp - sqrtf (damp * damp - 1.0f);
        }
        // the lines are coupled: each gets the input plus the sum of all outputs, minus its own
        float inL = 0, outL = 0, outR = 0;
        for (Line& d : lines) inL += d.filter;
        inL *= 0.25f;
        const float inR = inL + in2;
        inL = inL + in1;
        for (int n = 0; n < 8; n++) {
            Line& d = lines[n]; const int size = d.size;
            d.buf[d.write] = (float)((n & 1 ? inR : inL) - d.filter);
            if (++d.write >= size) d.write -= size;
            // read with cubic interpolation at a position that moves a little
            if (d.frac >= kScale) { d.read += d.frac >> kShift; d.frac &= kMask; }
            if (d.read >= size) d.read -= size;
            const int p = d.read;
            const float frac = (float)d.frac * (1.0 / (float)kScale);
            float a2 = frac * frac; a2 -= 1.0; a2 *= (1.0 / 6.0);
            float a1 = frac; a1 += 1.0; a1 *= 0.5;
            float am1 = a1 - 1.0; float a0 = 3.0 * a2; a1 -= a0; am1 -= a2; a0 -= frac;
            float vm1, v0, v1, v2;
            if (p > 0 && p < size - 2) { vm1 = d.buf[p - 1]; v0 = d.buf[p]; v1 = d.buf[p + 1]; v2 = d.buf[p + 2]; }
            else { vm1 = d.buf[(p - 1 + size) % size]; v0 = d.buf[p]; v1 = d.buf[(p + 1) % size]; v2 = d.buf[(p + 2) % size]; }
            v0 = (am1 * vm1 + a0 * v0 + a1 * v1 + a2 * v2) * frac + v0;
            d.frac += d.inc;
            v0 *= feedback;
            v0 = (d.filter - v0) * damp + v0;      // one-pole low-pass: high tones die first
            d.filter = v0;
            if (n & 1) outR += v0; else outL += v0;
            if (--d.count <= 0) nextSegment (d, n);
        }
        out1 = outL * 0.35f; out2 = outR * 0.35f;
    }

private:
    struct Line { int write = 0, size = 0, read = 0, frac = 0, inc = 0, seed = 0, count = 0; float filter = 0; std::vector<float> buf; };
    // delay time (s), random variation of it (s), how often it changes (1/s), random seed
    static constexpr float kP[8][4] = {
        {(float)(2473.0 / 48000.0), 0.0010f, 3.100f, 1966.0f},  {(float)(2767.0 / 48000.0), 0.0011f, 3.500f, 29491.0f},
        {(float)(3217.0 / 48000.0), 0.0017f, 1.110f, 22937.0f}, {(float)(3557.0 / 48000.0), 0.0006f, 3.973f, 9830.0f},
        {(float)(3907.0 / 48000.0), 0.0010f, 2.341f, 20643.0f}, {(float)(4127.0 / 48000.0), 0.0011f, 1.897f, 22937.0f},
        {(float)(2143.0 / 48000.0), 0.0017f, 0.891f, 29491.0f}, {(float)(1933.0 / 48000.0), 0.0006f, 3.221f, 14417.0f}};
    static const int kShift = 28, kScale = 0x10000000, kMask = 0x0FFFFFFF;

    // Draw a new target for a line's delay time and the read speed that gets it there.
    void nextSegment (Line& d, int n) {
        if (d.seed < 0) d.seed += 0x10000;
        d.seed = (d.seed * 15625 + 1) & 0xFFFF;
        if (d.seed >= 0x8000) d.seed -= 0x10000;
        d.count = (int)((sr / kP[n][2]) + 0.5);
        float prv = (float)d.write;
        prv -= ((float)d.read + ((float)d.frac / (float)kScale));
        while (prv < 0.0) prv += d.size;
        prv = prv / sr;
        float nxt = (float)d.seed * kP[n][1] / 32768.0;
        nxt = kP[n][0] + (nxt * 1.f);
        float inc = (prv - nxt) / (float)d.count;
        inc = inc * sr + 1.0;
        d.inc = (int)(inc * kScale + 0.5);
    }
    Line lines[8]; float sr = 48000, feedback = 0.97f, lpFreq = 10000, prevLp = 0, damp = 1;
};

} // namespace huiver
