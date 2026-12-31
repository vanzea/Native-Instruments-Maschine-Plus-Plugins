// Tests Knijp through its VST3 interface, the way a host uses it: knob pages, presets, changing the type,
// slow knob turns, saving, latency, side chain, the reduction meter, and random use at many block sizes.
//   host_knijp <bundle.vst3>
// Copyright (C) 2026 Jeroen van Zutphen. Licence: GPL-3.0.
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "knijp_model.h"
#include <chrono>
#include <cstdio>
#include <memory>
#include <random>
#include <vector>
using namespace Steinberg; using namespace Steinberg::Vst; using namespace knijp;
static int bad = 0;
static void check (bool ok, const std::string& what) { printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str ()); if (!ok) bad++; }
static std::string narrow (const TChar* s) { std::string o; for (; *s; s++) o += *s < 128 ? (char)*s : '?'; return o; }
struct Inst {
    IPtr<IComponent> comp; FUnknownPtr<IAudioProcessor> proc {nullptr}; FUnknownPtr<IEditController> ctrl {nullptr};
    ProcessData data; AudioBusBuffers ins[2], outs[1]; std::vector<float> buf[6]; float* pi[4]; float* po[2]; ParameterChanges in, out; double t = 0; float level = .5f, key = 0;
    Inst (VST3::Hosting::Module::Ptr& m, HostApplication& h, double fs = 48000) {
        for (auto& ci : m->getFactory ().classInfos ()) if (ci.category () == kVstAudioEffectClass) comp = m->getFactory ().createInstance<IComponent> (ci.ID ());
        comp->initialize (&h); proc = FUnknownPtr<IAudioProcessor> (comp); ctrl = FUnknownPtr<IEditController> (comp);
        ProcessSetup s {kRealtime, kSample32, 1024, fs}; proc->setupProcessing (s); comp->activateBus (kAudio, kInput, 0, true); comp->activateBus (kAudio, kInput, 1, true); comp->activateBus (kAudio, kOutput, 0, true); comp->setActive (true); proc->setProcessing (true);
        for (auto& b : buf) b.assign (1024, 0); for (int i = 0; i < 4; i++) pi[i] = buf[i].data (); po[0] = buf[4].data (); po[1] = buf[5].data ();
        for (int i = 0; i < 2; i++) { ins[i].numChannels = 2; ins[i].silenceFlags = 0; ins[i].channelBuffers32 = pi + 2 * i; } outs[0].numChannels = 2; outs[0].channelBuffers32 = po;
        data.numInputs = 2; data.inputs = ins; data.numOutputs = 1; data.outputs = outs; data.symbolicSampleSize = kSample32; data.inputParameterChanges = &in; data.outputParameterChanges = &out;
    }
    ~Inst () { proc->setProcessing (false); comp->setActive (false); comp->terminate (); }
    void knob (int id, double v) { int32 a, b; if (auto* q = in.addParameterData ((ParamID)id, a)) q->addPoint (0, v, b); }
    void both (int id, double v) { ctrl->setParamNormalized ((ParamID)id, v); knob (id, v); }
    // One block with a 200 Hz tone; what the plug-in reports goes back to the controller, as in a real host.
    void run (int n = 128, bool echo = false) {
        for (int i = 0; i < n; i++) { const float s = std::sin ((float)t); t += .02618; if (t > 6.2831853) t -= 6.2831853; pi[0][i] = s * level; pi[1][i] = s * level * .8f; pi[2][i] = pi[3][i] = s * key; }
        out.clearQueue (); data.numSamples = n; proc->process (data); in.clearQueue ();
        for (int32 i = 0; i < out.getParameterCount (); i++) { auto* q = out.getParameterData (i); int32 o; ParamValue v; q->getPoint (q->getPointCount () - 1, o, v); ctrl->setParamNormalized (q->getParameterId (), v); if (echo) knob ((int)q->getParameterId (), v); }
    }
    double db (int blocks) { double s = 0; for (int b = 0; b < blocks; b++) { run (); for (int i = 0; i < 128; i++) s += po[0][i] * po[0][i]; } return 10 * std::log10 (s / blocks / 128 + 1e-14); }
    std::string show (int id) { String128 s; ctrl->getParamStringByValue ((ParamID)id, ctrl->getParamNormalized ((ParamID)id), s); return narrow (s); }
};
static double presetNo (const char* name) { for (int i = 0; i < numPresets (); i++) if (!std::strcmp (fcmp::factory::factoryRows ()[(size_t)i].name, name)) return place (i, numPresets ()); printf ("no preset %s\n", name); return 0; }
int main (int argc, char** argv) {
    if (argc < 2) return 1;
    std::string error; auto m = VST3::Hosting::Module::create (argv[1], error); if (!m) { printf ("load failed: %s\n", error.c_str ()); return 1; }
    HostApplication h; for (auto& ci : m->getFactory ().classInfos ()) printf ("class %s, vendor %s, version %s, %s\n", ci.name ().c_str (), ci.vendor ().c_str (), ci.version ().c_str (), ci.subCategoriesString ().c_str ());
    const int thr = (int)Pid::thr, ratio = (int)Pid::ratio, atk = (int)Pid::atk, rel = (int)Pid::rel, mix = (int)Pid::mix;
    const auto T = [] (int i) { return place (i, numTypes ()); };
    { Inst a (m, h); const int n = a.ctrl->getParameterCount (); for (int i = 0; i < n; i++) { ParameterInfo pi; a.ctrl->getParameterInfo (i, pi); if (i % 8 == 0) printf ("\n  page %d:", i / 8 + 1); printf (" %s=%s |", narrow (pi.title).c_str (), a.show (pi.id).c_str ()); } printf ("\n"); check (n == kNumAll, "32 parameters"); }
    // Every preset through VST3 must equal the engine with the preset's own values.
    { double worst = -999; std::string who; for (int k = 0; k < numPresets (); k++) { Inst a (m, h); a.knob (kPreset, place (k, numPresets ())); auto& row = fcmp::factory::factoryRows ()[(size_t)k];
        fcdsp::RawParams p; p.v = row.values; p.modeSlot = fcdsp::resolveKey (row.modeKey)->slot; fcdsp::Resolution res; fcdsp::resolve (*fcdsp::bySlot (p.modeSlot), p, res); fcdsp::BlockParams b; b.slot = p.modeSlot; b.eng = res.eng;
        auto e = std::make_unique<fcdsp::EngineHost> (); fcdsp::HostConfig c; c.maxBlock = 1024; e->configure (c, b); std::vector<float> L (128), R (128); double er = 0, s = 1e-20;
        for (int q = 0; q < 700; q++) { a.run (); const float* in[2] = {a.pi[0], a.pi[1]}; float* o[2] = {L.data (), R.data ()}; fcdsp::ProcessIo io; io.in = in; io.numIn = 2; io.out = o; io.numOut = 2; io.n = 128; e->process (io, b); if (q > 400) for (int i = 0; i < 128; i++) { const double d = a.po[0][i] - L[i]; er += d * d; s += L[i] * L[i]; } }
        const double x = 10 * std::log10 (er / s + 1e-20); if (x > worst) { worst = x; who = row.name; } } printf ("  worst: %s %.0f dB\n", who.c_str (), worst); check (worst < -60, "all " + std::to_string (numPresets ()) + " presets through VST3 sound like the engine"); }
    // Knob <-> value for every type and control, and turning right always raises the number (or the steps).
    { bool ok = true; for (int t = 0; t < numTypes (); t++) { auto& d = *fcdsp::modeSlots ()[(size_t)t].entry->desc; for (int i = 0; i < kNumEngine; i++) { std::vector<const fcdsp::ParamSpec*> all {&d.params[(Pid)i].spec}; for (auto& x : d.params[(Pid)i].variants) all.push_back (&x.spec);
        for (auto* s : all) if (movable (*s)) for (int k = 0; k <= 200; k++) { const float v = knobToPlain ((Pid)i, *s, k / 200.); const float w = knobToPlain ((Pid)i, *s, plainToKnob ((Pid)i, *s, v)); if (std::fabs (v - w) > 1e-3f * std::max (1.f, std::fabs (v)) || std::fabs (fcdsp::snap ((Pid)i, *s, v).plain - v) > 1e-4f * std::max (1.f, std::fabs (v))) { if (ok) printf ("  %s %s: %g -> %g\n", d.name.data (), kNames[i], v, w); ok = false; } } } } check (ok, "each knob covers its type's range and only gives values that type has"); }
    { Inst a (m, h); a.both (thr, .4); a.both (atk, .31); a.both (rel, .77); a.run (); const std::string x = a.show (thr) + " " + a.show (atk) + " " + a.show (rel); std::string mid; for (int t : {2, 1, 12, 4, 0}) { a.both (kType, T (t)); a.run (128, true); a.run (128, true); a.run (); if (t) mid += "  " + a.show (kType) + ": " + a.show (thr) + ", " + a.show (atk) + ", " + a.show (rel); } const std::string y = a.show (thr) + " " + a.show (atk) + " " + a.show (rel); printf ("  %s >%s > %s\n", x.c_str (), mid.c_str (), y.c_str ()); check (x == y, "values survive a trip through four other types and back"); }
    { Inst a (m, h); a.both (kType, T (1)); a.run (); a.both (ratio, 0); a.run (); double v = 0; std::string seen = a.show (ratio); for (int i = 0; i < 100; i++) { v = std::min (1.0, a.ctrl->getParamNormalized ((ParamID)ratio) + .01); a.both (ratio, v); a.run (128, true); if (a.show (ratio) != seen.substr (seen.rfind (' ') + 1)) seen += " " + a.show (ratio); } check (seen == "2:1 4:1 10:1", "a slowly turned encoder reaches every step (" + seen + ")"); }
    { Inst a (m, h); a.both (kPreset, presetNo ("Vocal Grab")); a.run (); const std::string s = a.show (kType) + " " + a.show (thr) + " " + a.show (ratio); a.ctrl->setParamNormalized (kPreset, 0); a.run (); const std::string u = a.show (kType); Inst b (m, h); b.knob (kPreset, presetNo ("Vocal Grab")); b.run (); const std::string w = b.show (kType) + " " + b.show (thr) + " " + b.show (ratio); printf ("  %s / %s\n", s.c_str (), w.c_str ()); check (s == w && s.substr (0, 3) == "FET" && u == "CLEAN", "a preset moves the shown knobs, whichever side the host tells"); }
    { Inst a (m, h); a.both (kPreset, presetNo ("Vocal Grab")); a.run (); a.both (mix, .5); a.both (kOutLevel, .75); a.both (kDelta, 0); a.both (kLookMax, .5); a.run (); MemoryStream st; a.comp->getState (&st); Inst b (m, h); st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); bool ok = true;
      for (int id : kOrder) if (id != kGr) b.knob (id, a.ctrl->getParamNormalized ((ParamID)id)); b.run (); for (int id : kOrder) if (id != kGr) ok &= a.show (id) == b.show (id) && a.ctrl->getParamNormalized ((ParamID)id) == b.ctrl->getParamNormalized ((ParamID)id); a.db (600); b.db (600); check (ok && std::fabs (a.db (100) - b.db (100)) < .01, "a saved project comes back the same, also when the host then resends every knob"); }
    { Inst a (m, h); a.both (thr, 0); a.both (ratio, .8); a.level = .9f; a.db (400); const double loud = a.db (50), gr = a.ctrl->getParamNormalized (kGr) * Model::kGrRange; const std::string g = a.show (kGr); a.level = 0; a.db (4000); const double still = a.ctrl->getParamNormalized (kGr); printf ("  output %.1f dB, meter %s\n", loud, g.c_str ()); check (gr > 20 && loud < -20 && still < .01, "it compresses, and the meter shows it and returns"); }
    { Inst a (m, h); a.both (thr, 0); a.both (kExtKey, 1); a.level = .05f; a.key = 0; a.db (600); const double open = a.db (50); a.key = .9f; a.db (600); const double ducked = a.db (50); printf ("  %.1f dB without, %.1f dB with a signal on the side chain\n", open, ducked); check (open - ducked > 10, "the side chain ducks the sound"); }
    { Inst a (m, h); bool ok = true; for (int q = 0; q < 3; q++) for (int l = 0; l < 3; l++) { a.both (kQuality, q / 2.); a.both (kLookMax, l / 2.); a.run (); a.both (thr, 1); a.both (mix, .5); a.db (300); /* measure the delay with a click */ const int lat = (int)a.proc->getLatencySamples (); a.level = 0; a.db (400); int at = -1; float top = 0; for (int b = 0; b < 12; b++) { for (int c = 0; c < 128; c++) a.pi[0][c] = a.pi[1][c] = b == 0 && c == 0 ? .1f : 0; a.data.numSamples = 128; a.out.clearQueue (); a.proc->process (a.data); for (int c = 0; c < 128; c++) if (std::fabs (a.po[0][c]) > top) { top = std::fabs (a.po[0][c]); at = b * 128 + c; } } ok &= std::abs (at - lat) <= 1; printf ("  %s/%s: latency %d samples, click arrives at %d\n", a.show (kQuality).c_str (), a.show (kLookMax).c_str (), lat, at); a.level = .5f; } check (ok, "the reported latency is the real one, to one sample"); }
    { Inst a (m, h); a.both (kPreset, presetNo ("Vocal Grab")); a.both (kBypass, 1); a.db (200); const int lat = (int)a.proc->getLatencySamples (); std::vector<float> x, y; for (int b = 0; b < 40; b++) { a.run (); x.insert (x.end (), a.pi[0], a.pi[0] + 128); y.insert (y.end (), a.po[0], a.po[0] + 128); } bool same = true; for (size_t i = (size_t)lat; i < y.size (); i++) same &= y[i] == x[i - (size_t)lat]; check (same, "bypass passes the sound unchanged, sample for sample"); }
    // Random use: any knob, any type, any preset, any block size.
    { std::mt19937 g (3); std::uniform_real_distribution<double> u (0, 1); long wrong = 0; float top = 0; double secs = 0; for (double fs : {22050., 44100., 48000., 96000., 192000.}) { Inst a (m, h, fs); for (int b = 0; b < 60000; b++) { if (g () % 12 == 0) { int id = kOrder[g () % 31]; if (id == kQuality || id == kLookMax) if (g () % 8) id = thr; if (id == kBypass) id = kType; const double v = g () % 5 ? u (g) : g () % 2; if (g () % 2) a.both (id, v); else a.knob (id, v); } a.level = b / 200 % 3 ? 1.f : (b % 2 ? 0.f : 4.f); const int n = 1 + (int)(g () % 1024); a.run (n, g () % 2); secs += n / fs; for (int c = 0; c < n; c++) for (int k = 0; k < 2; k++) { if (!std::isfinite (a.po[k][c])) wrong++; top = std::max (top, std::fabs (a.po[k][c])); } } } printf ("  %.0f minutes of sound, highest peak %.1f\n", secs / 60, top); check (!wrong, "no bad samples in random use at 22 to 192 kHz"); }
    { Inst a (m, h); a.db (100); double worst = 0; for (int i = 0; i < 12; i++) { a.both (kQuality, (i % 3) / 2.); auto t0 = std::chrono::steady_clock::now (); a.run (); worst = std::max (worst, std::chrono::duration<double> (std::chrono::steady_clock::now () - t0).count ()); } printf ("  changing Quality takes at most %.2f ms on this machine\n", worst * 1000); }
    printf ("%s\n", bad ? "FAILED" : "all passed"); return bad;
}
