// Tests Diep through its VST3 interface: knob pages, presets, save and restore, and the sound of every
// preset against the browser page (tools/diep_reference.js).
//   host_diep <bundle.vst3> <reference.f32>
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "diep_engine.h"
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
using namespace Steinberg; using namespace Steinberg::Vst;
static int bad = 0;
static void check (bool ok, const std::string& what) { printf ("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str ()); if (!ok) bad++; }
static std::string narrow (const TChar* s) { std::string o; for (; *s; s++) o += *s < 128 ? (char)*s : '?'; return o; }
struct Inst {
    IPtr<IComponent> comp; FUnknownPtr<IAudioProcessor> proc {nullptr}; FUnknownPtr<IEditController> ctrl {nullptr};
    HostProcessData data; ParameterChanges in, out; EventList ev; ProcessContext ctx {};
    Inst (VST3::Hosting::Module::Ptr& m, HostApplication& h) {
        for (auto& ci : m->getFactory ().classInfos ()) if (ci.category () == kVstAudioEffectClass) { comp = m->getFactory ().createInstance<IComponent> (ci.ID ()); }
        comp->initialize (&h); proc = FUnknownPtr<IAudioProcessor> (comp); ctrl = FUnknownPtr<IEditController> (comp);
        ProcessSetup s {kRealtime, kSample32, 128, 48000}; proc->setupProcessing (s); comp->activateBus (kAudio, kOutput, 0, true); comp->activateBus (kEvent, kInput, 0, true); comp->setActive (true); proc->setProcessing (true);
        data.prepare (*comp, 128, kSample32); data.numSamples = 128; data.processContext = &ctx; data.inputParameterChanges = &in; data.outputParameterChanges = &out; data.inputEvents = &ev;
        ctx.state = ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid; ctx.tempo = 120;
    }
    ~Inst () { proc->setProcessing (false); comp->setActive (false); comp->terminate (); }
    void knob (ParamID id, double v) { int32 a, b; if (auto* q = in.addParameterData (id, a)) q->addPoint (0, v, b); }
    void note (double vel, int at) { Event e {}; e.type = Event::kNoteOnEvent; e.sampleOffset = at; e.noteOn.pitch = 60; e.noteOn.velocity = (float)vel; ev.addEvent (e); }
    void off (int n) { Event e {}; e.type = Event::kNoteOffEvent; e.noteOff.pitch = (int16)n; ev.addEvent (e); }
    void on (int n, double vel) { Event e {}; e.type = Event::kNoteOnEvent; e.noteOn.pitch = (int16)n; e.noteOn.velocity = (float)vel; ev.addEvent (e); }
    int run () { out.clearQueue (); proc->process (data); in.clearQueue (); ev.clear (); return out.getParameterCount (); }
};
static const int kB = 750;
static std::vector<float> phrase (Inst& a) {
    std::vector<float> y; auto at = [&] (int b) { switch (b) { case 0: a.on (31, 1); break; case 150: a.on (34, .7); break; case 155: a.off (31); break; case 260: a.off (34); break; case 300: a.on (27, .7); break; case 420: a.off (27); break; case 430: a.on (43, 1); break; case 520: a.off (43); break; } };
    for (int b = 0; b < kB; b++) { at (b); a.run (); const float* l = a.data.outputs[0].channelBuffers32[0]; const float* r = a.data.outputs[0].channelBuffers32[1]; for (int i = 0; i < 128; i++) if (l[i] != r[i]) bad++; y.insert (y.end (), l, l + 128); } return y; }
static double err (const std::vector<float>& a, const float* b) { double e = 0, s = 1e-20; for (size_t i = 0; i < a.size (); i++) { e += (a[i] - b[i]) * (a[i] - b[i]); s += b[i] * b[i]; } return 10 * std::log10 (e / s + 1e-20); }
int main (int argc, char** argv) {
    if (argc < 3) return 1;
    std::string error; auto m = VST3::Hosting::Module::create (argv[1], error); if (!m) { printf ("load failed: %s\n", error.c_str ()); return 1; }
    HostApplication h; for (auto& ci : m->getFactory ().classInfos ()) printf ("class %s, vendor %s, version %s\n", ci.name ().c_str (), ci.vendor ().c_str (), ci.version ().c_str ());
    std::vector<float> ref ((size_t)kB * 128 * diep::kNumPresets); FILE* f = fopen (argv[2], "rb"); if (!f || fread (ref.data (), 4, ref.size (), f) != ref.size ()) { printf ("no reference\n"); return 1; } fclose (f);
    const ParamID PRE = diep::kNumParams; const double step = 1.0 / (diep::kNumPresets - 1);
    { Inst a (m, h); const int n = a.ctrl->getParameterCount (); for (int i = 0; i < n; i++) { ParameterInfo pi; a.ctrl->getParameterInfo (i, pi); String128 s; a.ctrl->getParamStringByValue (pi.id, pi.defaultNormalizedValue, s); if (i % 8 == 0) printf ("\n  page %d:", i / 8 + 1); printf (" %s=%s %s |", narrow (pi.title).c_str (), narrow (s).c_str (), narrow (pi.units).c_str ()); } printf ("\n"); check (n == 25, "25 parameters"); }
    double worst = -999; for (int k = 0; k < diep::kNumPresets; k++) { Inst a (m, h); a.knob (PRE, k * step); const auto y = phrase (a); const double e = err (y, &ref[(size_t)k * kB * 128]); worst = std::max (worst, e); if (e > -80) printf ("  preset %d: %.0f dB\n", k, e); }
    check (worst < -80, "every preset sounds like the browser page: difference at most " + std::to_string ((int)worst) + " dB");
    { Inst a (m, h); bool ok = true; for (int k : {5, 0, 9}) { a.ctrl->setParamNormalized (PRE, k * step); a.knob (PRE, k * step); const int told = a.run (); ok &= told == diep::kNumParams; for (const auto* c = diep::kPresets[k].c; c->id >= 0; c++) ok &= std::fabs (a.ctrl->normalizedParamToPlain (c->id, a.ctrl->getParamNormalized (c->id)) - c->v) < 1e-6; } check (ok, "choosing a preset updates the shown values and tells the host"); }
    { Inst a (m, h); a.knob (diep::pVolume, .5); a.run (); a.knob (PRE, 5 * step); a.run (); a.knob (diep::pDrive, .33); a.run (); for (int i = 0; i < 40; i++) a.run (); MemoryStream st; a.comp->getState (&st); const auto want = phrase (a);
      Inst b (m, h); st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); b.knob (PRE, 5 * step); for (int i = 0; i < 40; i++) b.run ();
      check (err (phrase (b), want.data ()) < -80 && b.ctrl->getParamNormalized (diep::pDrive) == .33 && b.ctrl->getParamNormalized (diep::pVolume) == .5, "a saved project keeps changed knobs; Volume survives a preset"); }
    printf ("%s\n", bad ? "FAILED" : "all passed"); return bad;
}
