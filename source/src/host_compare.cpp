// Compares two builds of the same plug-in: same id, same knobs, same sound, and settings saved by the first
// one load in the second.   host_compare <old.vst3> <new.vst3>
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using namespace Steinberg; using namespace Steinberg::Vst;
struct Inst {
    VST3::Hosting::ClassInfo info; IPtr<IComponent> comp; FUnknownPtr<IAudioProcessor> proc {nullptr}; FUnknownPtr<IEditController> ctrl {nullptr}; HostProcessData data; ParameterChanges in, out; EventList ev; ProcessContext ctx {}; long at = 0; double sum = 0;
    Inst (VST3::Hosting::Module::Ptr& m, HostApplication& h) {
        for (auto& ci : m->getFactory ().classInfos ()) if (ci.category () == kVstAudioEffectClass) { info = ci; comp = m->getFactory ().createInstance<IComponent> (ci.ID ()); }
        comp->initialize (&h); proc = FUnknownPtr<IAudioProcessor> (comp); ctrl = FUnknownPtr<IEditController> (comp);
        ProcessSetup s {kRealtime, kSample32, 128, 48000}; proc->setupProcessing (s); for (int b = 0; b < comp->getBusCount (kAudio, kInput); b++) comp->activateBus (kAudio, kInput, b, b == 0); comp->activateBus (kAudio, kOutput, 0, true); comp->activateBus (kEvent, kInput, 0, true); comp->setActive (true); proc->setProcessing (true);
        data.prepare (*comp, 128, kSample32); data.numSamples = 128; data.processContext = &ctx; data.inputParameterChanges = &in; data.outputParameterChanges = &out; data.inputEvents = &ev;
        ctx.state = ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid | ProcessContext::kTimeSigValid | ProcessContext::kPlaying; ctx.tempo = 122; ctx.timeSigNumerator = ctx.timeSigDenominator = 4;
    }
    ~Inst () { proc->setProcessing (false); comp->setActive (false); comp->terminate (); }
    void knob (ParamID id, double v) { int32 a, b; ctrl->setParamNormalized (id, v); if (auto* q = in.addParameterData (id, a)) q->addPoint (0, v, b); }
    void run (std::vector<float>& y) {
        const long b = at / 128; ctx.projectTimeMusic = at * 122 / 60. / 48000;
        if (b % 90 == 5) { Event e {}; e.type = Event::kNoteOnEvent; e.noteOn.pitch = (int16)(36 + b / 90 % 12); e.noteOn.velocity = .9f; ev.addEvent (e); }
        if (b % 90 == 60) { Event e {}; e.type = Event::kNoteOffEvent; e.noteOff.pitch = (int16)(36 + b / 90 % 12); ev.addEvent (e); }
        if (data.numInputs > 0) for (int i = 0; i < 128; i++) { const double t = (at + i) % 23607 / 48000.; data.inputs[0].channelBuffers32[0][i] = data.inputs[0].channelBuffers32[1][i] = (float)(.8 * std::sin (330 * t) * std::exp (-9 * t)); }
        out.clearQueue (); proc->process (data); in.clearQueue (); ev.clear (); at += 128;
        for (int c = 0; c < 2; c++) for (int i = 0; i < 128; i++) y.push_back (data.outputs[0].channelBuffers32[c][i]);
    }
};
int main (int argc, char** argv) {
    std::string err; HostApplication h; if (argc < 3) return 1;
    auto m = VST3::Hosting::Module::create (argv[1], err), n = VST3::Hosting::Module::create (argv[2], err); if (!m || !n) { printf ("load failed %s\n", err.c_str ()); return 1; }
    Inst a (m, h), b (n, h); const bool id = a.info.ID () == b.info.ID () && a.info.vendor () == b.info.vendor () && a.info.subCategoriesString () == b.info.subCategoriesString (); bool knobs = a.ctrl->getParameterCount () == b.ctrl->getParameterCount ();
    for (int i = 0; i < a.ctrl->getParameterCount () && knobs; i++) { ParameterInfo x, y; a.ctrl->getParameterInfo (i, x); b.ctrl->getParameterInfo (i, y); knobs &= x.id == y.id && !memcmp (x.title, y.title, sizeof x.title) && x.defaultNormalizedValue == y.defaultNormalizedValue; }
    std::vector<float> x, y; for (int k = 0; k < 6000; k++) { a.run (x); b.run (y); } const bool sound = x == y; double s = 0; for (float v : x) s += v * v;
    // turn a few knobs in the old one, save, and open that in the new one
    for (int i = 1; i < a.ctrl->getParameterCount (); i += 3) { ParameterInfo p; a.ctrl->getParameterInfo (i, p); if (p.flags & (ParameterInfo::kIsReadOnly | ParameterInfo::kIsBypass)) continue; a.knob (p.id, i % 2 ? .37 : .62); } a.run (x);
    MemoryStream st, s2; a.comp->getState (&st); Inst c (n, h); st.seek (0, IBStream::kIBSeekSet, nullptr); c.comp->setState (&st); c.comp->getState (&s2); const bool saved = st.getSize () > 0 && st.getSize () == s2.getSize () && !memcmp (st.getData (), s2.getData (), st.getSize ());
    printf ("%-4s %-12s %s -> %-18s %s | id %d knobs %d sound %d (%.0f dB) saved %d\n", id && knobs && sound && saved ? "ok" : "FAIL", a.info.name ().c_str (), a.info.version ().c_str (), b.info.name ().c_str (), b.info.version ().c_str (), id, knobs, sound, 10 * std::log10 (s / x.size () + 1e-14), saved);
    return !(id && knobs && sound && saved);
}
