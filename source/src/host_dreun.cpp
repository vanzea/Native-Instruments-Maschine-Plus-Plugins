// Tests Dreun through its VST3 interface, as a host would use it: the knob pages, the preset knob on
// the audio side and on the controller side, save and restore, and the sound against the engine.
//   host_dreun <bundle.vst3>
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "dreun_engine.h"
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
        ProcessSetup s {kRealtime, kSample32, 256, 48000}; proc->setupProcessing (s); comp->activateBus (kAudio, kOutput, 0, true); comp->activateBus (kEvent, kInput, 0, true); comp->setActive (true); proc->setProcessing (true);
        data.prepare (*comp, 256, kSample32); data.numSamples = 256; data.processContext = &ctx; data.inputParameterChanges = &in; data.outputParameterChanges = &out; data.inputEvents = &ev;
        ctx.state = ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid; ctx.tempo = 120;
    }
    ~Inst () { proc->setProcessing (false); comp->setActive (false); comp->terminate (); }
    void knob (ParamID id, double v) { int32 a, b; if (auto* q = in.addParameterData (id, a)) q->addPoint (0, v, b); }
    void note (double vel, int at) { Event e {}; e.type = Event::kNoteOnEvent; e.sampleOffset = at; e.noteOn.pitch = 60; e.noteOn.velocity = (float)vel; ev.addEvent (e); }
    int run () { out.clearQueue (); proc->process (data); in.clearQueue (); ev.clear (); return out.getParameterCount (); }
    std::vector<float> kick () { for (int b = 0; b < 800; b++) run ();   // let an earlier kick (4 s at most) end first
        std::vector<float> y; note (1, 0); for (int b = 0; b < 200; b++) { run (); y.insert (y.end (), data.outputs[0].channelBuffers32[0], data.outputs[0].channelBuffers32[0] + 256); } return y; }
};
static double maxDiff (const std::vector<float>& a, const std::vector<float>& b) { double d = 0; for (size_t i = 0; i < a.size (); i++) d = std::max (d, (double)std::fabs (a[i] - b[i])); return d; }
static std::vector<float> direct (int preset) {
    auto e = std::make_unique<dreun::Engine> (); e->setSampleRate (48000); e->reset (); dreun::loadPreset (preset, e->p); e->noteOn (60, 1, 0);
    std::vector<float> y (200 * 256), r (256); for (int b = 0; b < 200; b++) e->process (y.data () + b * 256, r.data (), 256, false, 0, 120); return y;
}
int main (int argc, char** argv) {
    std::string err; auto m = VST3::Hosting::Module::create (argc > 1 ? argv[1] : "", err); if (!m) { printf ("load failed: %s\n", err.c_str ()); return 1; }
    HostApplication h; for (auto& ci : m->getFactory ().classInfos ()) printf ("class %s, vendor %s, version %s\n", ci.name ().c_str (), ci.vendor ().c_str (), ci.version ().c_str ());
    const ParamID PRE = 200; const double step = 1.0 / (dreun::kNumPresets - 1);
    { Inst a (m, h); const int n = a.ctrl->getParameterCount (); printf ("%d parameters on %.1f pages\n", n, n / 8.0); bool all[dreun::kNumSound] = {};
      for (int i = 0; i < n; i++) { ParameterInfo pi; a.ctrl->getParameterInfo (i, pi); String128 s; a.ctrl->getParamStringByValue (pi.id, pi.defaultNormalizedValue, s); if (pi.id < dreun::kNumSound) all[pi.id] = true;
        if (i % 8 == 0) printf ("  page %2d:", i / 8 + 1); printf (" %s=%s%s%s |", narrow (pi.title).c_str (), narrow (s).c_str (), pi.units[0] ? " " : "", narrow (pi.units).c_str ()); if (i % 8 == 7 || i == n - 1) printf ("\n"); }
      bool ok = true; for (bool b : all) ok &= b; check (ok && n % 8 == 0, "every sound parameter is on a page, pages are full"); }
    { Inst a (m, h); check (maxDiff (a.kick (), direct (0)) < 1e-6, "default kick through VST3 equals the engine");
      bool ok = true; int told = 0; for (int k : {3, 0, 5, 1, 0, 6}) { a.knob (PRE, k * step); told = a.run (); const double d = maxDiff (a.kick (), direct (k)); if (d >= 1e-6) printf ("  preset %d differs by %g\n", k, d); ok &= d < 1e-6 && told == dreun::kNumSound; } check (ok, "preset chosen on the audio side: sound changes, host is told all values"); }
    { Inst a (m, h); bool ok = true; for (int k : {3, 0, 5}) { a.ctrl->setParamNormalized (PRE, k * step); a.knob (PRE, k * step); a.run (); ok &= maxDiff (a.kick (), direct (k)) < 1e-6; double P[dreun::kNumSound]; dreun::loadPreset (k, P); for (int i = 0; i < dreun::kNumSound; i++) ok &= std::fabs (a.ctrl->normalizedParamToPlain (i, a.ctrl->getParamNormalized (i)) - P[i]) < 1e-6; } check (ok, "preset chosen on both sides: sound and shown values change"); }
    { Inst a (m, h); a.knob (PRE, 2 * step); a.run (); a.knob (dreun::osc1_pitch, .5); a.knob (dreun::tx_fold, .6); a.knob (201, .7); a.run (); MemoryStream st; a.comp->getState (&st); auto want = a.kick ();
      Inst b (m, h); st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); int64 end; st.seek (0, IBStream::kIBSeekSet, nullptr); b.ctrl->setComponentState (&st); (void)end;
      b.knob (PRE, 2 * step); b.run (); for (int k = 0; k < 40; k++) b.run ();   // hosts repeat the preset value after loading: it must not wipe the tweaks
      check (maxDiff (b.kick (), want) < 2e-4 && b.ctrl->getParamNormalized (dreun::osc1_pitch) == .5, "saved project comes back with the changed knobs, preset is not re-applied"); }
    { Inst a (m, h); a.knob (203, 1); a.ctx.state |= ProcessContext::kPlaying; int hits = 0, quiet = 99999; a.knob (dreun::osc1_decay, .1); for (int b = 0; b < 1875; b++) { a.ctx.projectTimeMusic = b * 256 / 24000.0; a.run (); for (int k = 0; k < 256; k++) { const float x = std::fabs (a.data.outputs[0].channelBuffers32[0][k]); if (x > .02 && quiet > 2000) hits++; quiet = x > .001 ? 0 : quiet + 1; } } check (hits == 20, "Groove: 20 kicks in 10 s at 120 BPM (got " + std::to_string (hits) + ")"); }
    printf ("%s\n", bad ? "FAILED" : "all passed"); return bad;
}
