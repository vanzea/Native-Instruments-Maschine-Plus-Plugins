// Knijp - what the knobs mean.
// Copyright (C) 2026 Jeroen van Zutphen. Licence: GPL-3.0, see LICENSE.
//
// THE PROBLEM THIS FILE SOLVES
// The FCompressor engine has 14 compressor types that share one set of 22 controls. Each type uses its
// own part of a control: Attack runs from 0.005 to 300 ms, but the FET uses only 0.02 to 0.8 ms of that,
// and the bus compressor only six fixed positions. On the Maschine+, where you turn a knob without seeing
// a scale, most of the turn would then do nothing.
//
// So here a knob always covers exactly the range of the current type, from end to end. What is remembered
// is the real value ("raw", in dB, ms and so on). When you change the type, the raw values stay and the
// knobs move to where those values lie in the new type. A value the new type can't do is shown as the
// nearest one it can, but not forgotten: turn back to the first type and it returns.
//
// A control can be live, or fixed by the circuit, or absent in a type. Turning a fixed or absent one does
// nothing; the display then shows the fixed value in brackets, or "-".
#pragma once
#include "fcdsp/modes/Registry.h"
#include "fcdsp/params/HostParams.h"
#include "fcdsp/params/Resolve.h"
#include "fcdsp/params/Text.h"
#include "fcdsp/engine/EngineHost.h"
#include "plugin/portable/FactoryData.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>

namespace knijp {
using fcdsp::Pid;

// Parameter ids. An id must never change meaning between versions, because projects refer to it.
// 0..21 are the engine's own 22 controls, in the engine's order (Pid).
enum Id { kPreset = 22, kType, kOutLevel, kExtKey, kListen, kDelta, kQuality, kLookMax, kBypass, kGr, kNumAll };
static const int kNumEngine = (int)fcdsp::kNumModeParams;
static_assert (fcdsp::kNumModeParams == 22 && (int)Pid::thr == 0 && (int)Pid::mix == 18 && (int)Pid::s2rel == 21, "the ids above depend on this order");

// The order in which the host shows them: Maschine puts eight on a page.
static const int kOrder[kNumAll] = {
    kPreset, kType, (int)Pid::thr, (int)Pid::ratio, (int)Pid::atk, (int)Pid::rel, (int)Pid::makeup, (int)Pid::mix,             // 1: compressor
    (int)Pid::knee, (int)Pid::range, (int)Pid::tmode, (int)Pid::hold, (int)Pid::voice, (int)Pid::drive, (int)Pid::automu, kOutLevel,   // 2: shape and colour
    (int)Pid::det, (int)Pid::schpf, (int)Pid::sce, kExtKey, kListen, (int)Pid::link, (int)Pid::stmode, kDelta,                 // 3: what it listens to
    (int)Pid::s2thr, (int)Pid::s2atk, (int)Pid::s2rel, (int)Pid::look, kLookMax, kQuality, kBypass, kGr};                       // 4: limiter and setup
static const char* const kNames[kNumAll] = {
    "Threshold", "Ratio", "Knee", "Range", "Attack", "Release", "Mode", "Hold", "Lookahead", "Detector", "SC HighPass", "SC Tilt", "Link", "Stereo",
    "Voice", "Drive", "Makeup", "AutoGain", "Mix", "Lim Thresh", "Lim Attack", "Lim Release",
    "Preset", "Type", "Output", "Ext Key", "SC Listen", "Delta", "Quality", "Look Max", "Bypass", "Reduction"};

inline int numTypes () { return (int)fcdsp::modeSlots ().size (); }
inline int numPresets () { return (int)fcmp::factory::factoryRows ().size (); }
inline int pick (double n, int count) { return std::min (count - 1, std::max (0, (int)std::lround (n * (count - 1)))); }
inline double place (int i, int count) { return count > 1 ? (double)i / (count - 1) : 0; }

// ---- one control: from knob position (0..1) to real value and back, for the type's own range -------------
// Some hardware dials run the other way: turning up the INPUT of a FET compressor lowers the threshold.
// "invert" marks those, so that turning right always raises the number on the display.
inline bool movable (const fcdsp::ParamSpec& s)
{
    return s.kind == fcdsp::Kind::continuous || s.kind == fcdsp::Kind::stepped || s.kind == fcdsp::Kind::hybrid;
}
static const double kEdge = .08;      // hybrid: the part of the turn that each separate step beside the range gets
inline float knobToPlain (Pid p, const fcdsp::ParamSpec& s, double n)
{
    n = std::min (1.0, std::max (0.0, n)); if (s.display.invert) n = 1 - n;
    if (s.kind == fcdsp::Kind::stepped) return s.steps[(size_t)pick (n, (int)s.steps.size ())].plain;
    if (s.kind == fcdsp::Kind::hybrid) {                       // a range with separate steps below and above it
        int below = 0; for (auto& t : s.steps) below += t.plain < s.lo;
        const int above = (int)s.steps.size () - below; const double a = below * kEdge, b = 1 - above * kEdge;
        if (n < a) return s.steps[(size_t)std::min (below - 1, (int)(n / kEdge))].plain;
        if (n > b) return s.steps[(size_t)std::min ((int)s.steps.size () - 1, below + (int)((n - b) / kEdge))].plain;
        n = (n - a) / (b - a);
    }
    const double lo = fcdsp::toNorm (p, s.lo), hi = fcdsp::toNorm (p, s.hi);
    return std::min (s.hi, std::max (s.lo, n <= 0 ? s.lo : n >= 1 ? s.hi : fcdsp::toPlain (p, (float)(lo + (hi - lo) * n))));
}
inline double plainToKnob (Pid p, const fcdsp::ParamSpec& s, float v)
{
    double n;
    const auto nearest = [&] { int best = 0; for (int i = 1; i < (int)s.steps.size (); i++) if (std::fabs (s.steps[(size_t)i].plain - v) < std::fabs (s.steps[(size_t)best].plain - v)) best = i; return best; };
    const double lo = fcdsp::toNorm (p, s.lo), hi = fcdsp::toNorm (p, s.hi);
    if (s.kind == fcdsp::Kind::stepped) n = place (nearest (), (int)s.steps.size ());
    else {
        n = hi > lo ? (fcdsp::toNorm (p, std::min (s.hi, std::max (s.lo, v))) - lo) / (hi - lo) : 0;
        if (s.kind == fcdsp::Kind::hybrid) {
            int below = 0; for (auto& t : s.steps) below += t.plain < s.lo;
            const int above = (int)s.steps.size () - below; const double a = below * kEdge, b = 1 - above * kEdge;
            if (v < s.lo) n = (nearest () + .5) * kEdge;
            else if (v > s.hi) n = b + (nearest () - below + .5) * kEdge;
            else n = a + n * (b - a);
        }
    }
    n = std::min (1.0, std::max (0.0, n));
    return s.display.invert ? 1 - n : n;
}

// The engine writes its texts for a graphical window. Maschine's display gets plain characters.
inline std::string plainText (const char* s)
{
    std::string o;
    static const struct { const char *from, *to; } map[] = {{"\xE2\x88\x92", "-"}, {"\xE2\x80\x93", "-"}, {"\xC2\xB5", "u"}, {"\xE2\x88\x9E", "inf"}, {"\xC2\xB7", "/"}, {"\xE2\x89\xA4", "<"}, {"\xE2\x86\x92", ">"}};
    while (*s) {
        bool done = false;
        for (auto& m : map) if (!std::strncmp (s, m.from, std::strlen (m.from))) { o += m.to; s += std::strlen (m.from); done = true; break; }
        if (!done) { if ((unsigned char)*s < 128) o += *s; s++; }
    }
    for (size_t at; (at = o.find (" MS/")) != std::string::npos;) o.replace (at, 4, " ms/");      // "AUTO 100 ms/1.5 s"
    static const struct { const char *from, *to; } unit[] = {{" DB/OCT", " dB/oct"}, {" DBU", " dBu"}, {" DB", " dB"}, {" MS", " ms"}, {" HZ", " Hz"}, {" uS", " us"}, {" S", " s"}};
    for (auto& u : unit) {      // only at the end, or before a closing bracket
        const size_t n = std::strlen (u.from); size_t e = o.size (); if (e && o[e - 1] == ')') e--;
        if (e >= n && !o.compare (e - n, n, u.from)) { o.replace (e - n, n, u.to); break; }
    }
    return o;
}

// ---- all knobs together ----------------------------------------------------------------------------------
class Model
{
public:
    Model ()
    {
        fcmp::factory::factoryRows ();                 // build the preset table now, not on the audio thread
        for (auto& v : val) v = 0;
        val[kOutLevel] = .5; val[kQuality] = .5;         // 0 dB; STD
        load (0); refresh (); changedAudio = changedCtrl = 0;
    }
    // A knob arrives from the host. Audio and controller thread may both report the same movement; the
    // second one finds nothing changed. Returns true when something changed.
    bool set (int id, double n)
    {
        if (id < 0 || id >= kNumAll || id == kGr || !(n >= 0 && n <= 1)) return false;
        Guard g (lock);
        if (val[id].load () == n) return false;
        const double before = val[id].load (); val[id] = n;
        if (id == kPreset) { if (pick (n, numPresets ()) == pick (before, numPresets ())) return true; load (pick (n, numPresets ())); }
        else if (id < kNumEngine) {
            fcdsp::ParamView v; fcdsp::resolveView (type (), rawParams (), v);
            const auto& s = *v.spec[(size_t)id]; if (movable (s)) raw[id] = knobToPlain ((Pid)id, s, n);
        }
        refresh (); return true;
    }
    double get (int id) const { return val[id].load (); }
    int typeIndex () const { return pick (val[kType].load (), numTypes ()); }
    const fcdsp::ModeEntry& entry () const { return *fcdsp::modeSlots ()[(size_t)typeIndex ()].entry; }
    const fcdsp::ModeDescriptor& type () const { return *entry ().desc; }
    fcdsp::Quality quality () const { return (fcdsp::Quality)pick (val[kQuality].load (), 3); }
    fcdsp::LookaheadBudget budget () const { return (fcdsp::LookaheadBudget)pick (val[kLookMax].load (), 3); }
    float outputDb () const { return (float)(val[kOutLevel].load () * 48 - 24); }
    bool on (int id) const { return val[id].load () > .5; }
    fcdsp::RawParams rawParams () const
    {
        fcdsp::RawParams r; for (int i = 0; i < kNumEngine; i++) r.v[(size_t)i] = raw[i].load ();
        r.modeSlot = fcdsp::modeSlots ()[(size_t)typeIndex ()].slot; r.budget = budget (); return r;
    }
    // Everything the engine needs for the next block.
    fcdsp::BlockParams block () const
    {
        const fcdsp::RawParams r = rawParams (); fcdsp::Resolution res; fcdsp::resolve (entry (), r, res);
        fcdsp::BlockParams b; b.slot = r.modeSlot; b.eng = res.eng; b.outputDb = outputDb ();
        b.bypass = on (kBypass); b.delta = on (kDelta); b.listen = on (kListen); b.extKey = on (kExtKey); return b;
    }
    // What the display shows for a knob position.
    std::string text (int id, double n) const
    {
        char s[80];
        switch (id) {
            case kPreset: return fcmp::factory::factoryRows ()[(size_t)pick (n, numPresets ())].name;
            case kType: return std::string (fcdsp::modeSlots ()[(size_t)pick (n, numTypes ())].entry->desc->name);
            case kOutLevel: snprintf (s, sizeof (s), "%+.1f dB", n * 48 - 24); return s;
            case kQuality: return pick (n, 3) == 0 ? "Eco" : pick (n, 3) == 1 ? "Std" : "HQ";
            case kLookMax: return pick (n, 3) == 0 ? "Off" : pick (n, 3) == 1 ? "5 ms" : "20 ms";
            case kGr: snprintf (s, sizeof (s), "%.1f dB", n > .001 ? n * -kGrRange : 0.0); return s;
            default: if (id >= kNumEngine) return n > .5 ? "On" : "Off";
        }
        const fcdsp::RawParams r = rawParams (); fcdsp::ParamView v; fcdsp::resolveView (type (), r, v);
        const auto& spec = *v.spec[(size_t)id];
        if (movable (spec) && !(id == (int)Pid::look && budget () == fcdsp::LookaheadBudget::off)) fcdsp::formatHost (entry (), r, (Pid)id, knobToPlain ((Pid)id, spec, n), s, sizeof (s));
        else fcdsp::formatValue (v, (Pid)id, s, sizeof (s));
        return plainText (s);
    }
    static constexpr double kGrRange = 40;      // the reduction meter runs from 0 to -40 dB
    // Knobs that moved by themselves (a preset or another type), one bit each: for the audio side to tell
    // the host, and for the controller side.
    std::atomic<uint32_t> changedAudio {0}, changedCtrl {0};

    // Saving: the real values first, then the knob positions.
    void save (double* out) const { for (int i = 0; i < kNumEngine; i++) out[i] = raw[i].load (); for (int i = 0; i < kNumAll; i++) out[kNumEngine + i] = i == kGr ? 0 : val[i].load (); }
    void restore (const double* in)
    {
        Guard g (lock);
        for (int i = 0; i < kNumEngine; i++) raw[i] = std::isfinite (in[i]) ? fcdsp::legal ((Pid)i, (float)in[i]) : fcdsp::kHostParams[(size_t)i].def;
        for (int i = 0; i < kNumAll; i++) { const double v = in[kNumEngine + i]; val[i] = v >= 0 && v <= 1 ? v : 0.0; }
        refresh ();
    }
    static const int kStateValues = kNumEngine + kNumAll;

private:
    struct Guard { std::atomic_flag& f; Guard (std::atomic_flag& x) : f (x) { while (f.test_and_set (std::memory_order_acquire)) {} } ~Guard () { f.clear (std::memory_order_release); } };
    // Take the values of a preset. A preset sets the type and all 22 controls, not the setup and listen knobs.
    void load (int index)
    {
        const auto& row = fcmp::factory::factoryRows ()[(size_t)index]; int t = 0;
        for (int i = 0; i < numTypes (); i++) if (fcdsp::modeSlots ()[(size_t)i].key == row.modeKey) t = i;
        for (int i = 0; i < kNumEngine; i++) raw[i] = row.values[(size_t)i];
        if (typeIndex () != t || index == 0) { val[kType] = place (t, numTypes ()); mark (kType); }
    }
    // Move every knob whose position no longer stands for the value in use. A knob you are turning stays
    // where it is, also between two steps, so that a slowly turned encoder doesn't get stuck.
    void refresh ()
    {
        fcdsp::RawParams r = rawParams (); r.budget = fcdsp::LookaheadBudget::ms20;      // Lookahead keeps its place while Look Max is off
        fcdsp::ParamView v; fcdsp::resolveView (type (), r, v);
        for (int i = 0; i < kNumEngine; i++) {
            const auto& s = *v.spec[(size_t)i]; const float want = v.p[(size_t)i].plain;
            if (!movable (s)) continue;
            const float have = knobToPlain ((Pid)i, s, val[i].load ());
            if (std::fabs (have - want) > 1e-4f * std::max (1.f, std::fabs (want)) && have != want) { val[i] = plainToKnob ((Pid)i, s, want); mark (i); }
        }
    }
    void mark (int id) { changedAudio |= 1u << id; changedCtrl |= 1u << id; }
    std::atomic<float> raw[22];
    std::atomic<double> val[kNumAll];
    std::atomic_flag lock = ATOMIC_FLAG_INIT;
};
} // namespace knijp
