// Tests Rondzing through its VST3 interface: knob pages, presets, MIDI mapping, Kill, stopping, save and
// restore, and the sound of every preset against the engine (which test_rondzing.cpp compares with
// the page).
//   host_rondzing <bundle.vst3>
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "rondzing_engine.h"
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
using rondzing::kNumPresets; using rondzing::kNumParams;
static double db (Inst& a, int blocks) { double s = 0; for (int b = 0; b < blocks; b++) { a.run (); const float* l = a.data.outputs[0].channelBuffers32[0]; for (int i = 0; i < 128; i++) s += l[i] * l[i]; } return 10 * std::log10 (s / blocks / 128 + 1e-14); }
int main (int argc, char** argv) {
    if (argc < 2) return 1;
    std::string error; auto m = VST3::Hosting::Module::create (argv[1], error); if (!m) { printf ("load failed: %s\n", error.c_str ()); return 1; }
    HostApplication h; for (auto& ci : m->getFactory ().classInfos ()) printf ("class %s, vendor %s, version %s\n", ci.name ().c_str (), ci.vendor ().c_str (), ci.version ().c_str ());
    const ParamID PRE = kNumParams, KILL = PRE + 1, WHEEL = PRE + 4, BEND = PRE + 5, SUST = PRE + 6; const double step = 1.0 / (kNumPresets - 1);
    { Inst a (m, h); const int n = a.ctrl->getParameterCount (); for (int i = 0; i < n; i++) { ParameterInfo pi; a.ctrl->getParameterInfo (i, pi); String128 s; a.ctrl->getParamStringByValue (pi.id, pi.defaultNormalizedValue, s); if (i % 8 == 0) printf ("\n  page %d:", i / 8 + 1); printf (" %s=%s |", narrow (pi.title).c_str (), narrow (s).c_str ()); } printf ("\n"); check (n == 30, "30 parameters");
      FUnknownPtr<IMidiMapping> mm (a.ctrl); ParamID x = 0, y = 0, z = 0; check (mm && mm->getMidiControllerAssignment (0, 0, kCtrlModWheel, x) == kResultTrue && mm->getMidiControllerAssignment (0, 0, kPitchBend, y) == kResultTrue && mm->getMidiControllerAssignment (0, 0, kCtrlSustainOnOff, z) == kResultTrue && x == WHEEL && y == BEND && z == SUST, "wheel, bend and sustain are mapped"); }
    double worst = 0; for (int k = 0; k < kNumPresets; k++) { Inst a (m, h); a.knob (PRE, k * step); auto e = std::make_unique<rondzing::Engine> (); for (int i = 0; i < kNumParams; i++) e->p[i] = rondzing::toPlain (i, rondzing::toNorm (i, rondzing::kPresets[k].v[i])); float L[128], R[128]; double er = 0, s = 1e-20;
        for (int b = 0; b < 600; b++) { if (b == 0 || b == 200) { const int n = b ? 55 : 43; a.on (n, .8f); e->noteOn (n, .8f, 0); } if (b == 100 || b == 400) { a.off (b == 100 ? 43 : 55); e->noteOff (b == 100 ? 43 : 55, 0); } a.run (); e->process (L, R, 128); for (int i = 0; i < 128; i++) { const double d = a.data.outputs[0].channelBuffers32[0][i] - L[i], f = a.data.outputs[0].channelBuffers32[1][i] - R[i]; er += d * d + f * f; s += L[i] * L[i] + R[i] * R[i]; } }
        const double x = 10 * std::log10 (er / s + 1e-20); printf ("  %-13s %.0f dB\n", rondzing::kPresets[k].name, x); worst = k ? std::max (worst, x) : x; }
    check (worst < -60, "every preset through VST3 sounds like the engine");
    { Inst a (m, h); a.knob (PRE, 4 * step); a.run (); a.on (48, 1); db (a, 200); a.off (48); const double on = db (a, 800); a.knob (KILL, 1); db (a, 20); const double dead = db (a, 200); a.knob (KILL, 0); a.on (48, 1); const double again = db (a, 200); check (on > -40 && dead < -130 && again > -40, "scrape lingers, Kill silences it, and it plays again"); }
    { Inst a (m, h); a.ctx.state |= ProcessContext::kPlaying; a.knob (PRE, 4 * step); a.run (); a.on (48, 1); db (a, 200); a.off (48); const double on = db (a, 800); a.ctx.state &= ~ProcessContext::kPlaying; db (a, 2000); const double off = db (a, 200); check (on > -40 && off < -80, "a lingering scrape dies when the host stops"); }
    { Inst a (m, h); bool ok = true; for (int k : {5, 0, 7}) { a.ctrl->setParamNormalized (PRE, k * step); a.knob (PRE, k * step); ok &= a.run () == kNumParams; for (int i = 0; i < kNumParams; i++) ok &= std::fabs (rondzing::toPlain (i, a.ctrl->getParamNormalized (i)) - rondzing::kPresets[k].v[i]) < 1e-9; } check (ok, "choosing a preset updates the shown values and tells the host"); }
    { Inst a (m, h); a.knob (PRE, 3 * step); a.run (); a.knob (rondzing::grit, .77); a.knob (KILL, 1); a.run (); MemoryStream st; a.comp->getState (&st); Inst b (m, h); st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); b.knob (PRE, 3 * step); b.run (); check (b.ctrl->getParamNormalized (rondzing::grit) == .77 && b.ctrl->getParamNormalized (KILL) == 0 && b.ctrl->getParamNormalized (rondzing::mix) == rondzing::toNorm (rondzing::mix, rondzing::kPresets[3].v[rondzing::mix]), "a saved project keeps changed knobs; Kill is not saved"); }
    printf ("%s\n", bad ? "FAILED" : "all passed"); return bad;
}
