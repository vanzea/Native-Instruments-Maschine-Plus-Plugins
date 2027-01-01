// host_cc.cpp - checks the MIDI controllers of a plug-in: which CC moves which knob, that the knob is the one at that
// place of the page, that no number that keyboards use otherwise is taken, and that moving it changes the plug-in.
// Usage: host_cc <bundle> [list]
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include <cstdio>
#include <set>
#include <string>
#include <vector>
using namespace Steinberg; using namespace Steinberg::Vst;
static std::string nar (const TChar* s) { std::string o; for (; *s; s++) o += *s < 127 ? (char)*s : '?'; return o; }
int main (int argc, char** argv)
{
    std::string err; auto m = VST3::Hosting::Module::create (argv[1], err); if (!m) { puts (err.c_str ()); return 1; }
    HostApplication h; IPtr<IComponent> c; std::string name; for (auto& ci : m->getFactory ().classInfos ()) if (ci.category () == kVstAudioEffectClass) { c = m->getFactory ().createInstance<IComponent> (ci.ID ()); name = ci.name () + " " + ci.version (); }
    c->initialize (&h); FUnknownPtr<IAudioProcessor> p (c); FUnknownPtr<IEditController> e (c); FUnknownPtr<IMidiMapping> mm (c);
    if (!mm) { printf ("%-26s no MIDI mapping\n", name.c_str ()); return 2; }
    const bool list = argc > 2; const int B = 128; ProcessSetup s {kRealtime, kSample32, B, 48000}; p->setupProcessing (s); if (c->getBusCount (kAudio, kOutput)) c->activateBus (kAudio, kOutput, 0, true); c->activateBus (kEvent, kInput, 0, true); c->setActive (true); p->setProcessing (true);
    HostProcessData d; d.prepare (*c, B, kSample32); d.numSamples = B; ParameterChanges in, out; EventList ev; ProcessContext ctx {}; ctx.state = ProcessContext::kTempoValid; ctx.tempo = 120; d.processContext = &ctx; d.inputParameterChanges = &in; d.outputParameterChanges = &out; d.inputEvents = &ev;
    auto run = [&] (int n) { for (int i = 0; i < n; i++) { out.clearQueue (); p->process (d); in.clearQueue (); for (int k = 0; k < out.getParameterCount (); k++) { auto* q = out.getParameterData (k); int32 o; ParamValue x; if (q->getPointCount () && q->getPoint (q->getPointCount () - 1, o, x) == kResultTrue) e->setParamNormalized (q->getParameterId (), x); } } };
    auto state = [&] { MemoryStream st; c->getState (&st); return std::string (st.getData (), (size_t)st.getSize ()); };
    const int ninth = name.find ("Kelder") == 0 ? 16 : name.find ("Dreun") == 0 ? 12 : 9;      // these two have more than ten pages
    run (20); static const int first[10] = {12, 20, 40, 48, 56, 70, 78, 86, 102, 110}; int mapped = 0, wrong = 0, dead = 0, skipped = 0; std::set<ParamID> seen; std::string extra;
    for (int cc = 0; cc < 131; cc++) {
        int place = -1; for (int k = 0; k < 10; k++) if (cc >= first[k] && cc < first[k] + 8) place = (k < 8 ? k : ninth - 1 + k - 8) * 8 + cc - first[k];
        ParamID id = 0; const bool ok = mm->getMidiControllerAssignment (0, 0, (CtrlNumber)cc, id) == kResultTrue; ParamID id9 = 0; const bool ok9 = mm->getMidiControllerAssignment (0, 9, (CtrlNumber)cc, id9) == kResultTrue; wrong += ok != ok9 || (ok && id != id9);
        ParameterInfo pi {}; const bool there = place >= 0 && place < e->getParameterCount () && e->getParameterInfo (place, pi) == kResultTrue;
        if (place < 0) { if (ok) { for (int i = 0; i < e->getParameterCount (); i++) { ParameterInfo q; e->getParameterInfo (i, q); if (q.id == id) extra += " " + std::to_string (cc) + "=" + nar (q.title); } if (cc != 1 && cc != 64 && cc < 128) wrong++; } continue; }
        if (!ok) { if (there) { skipped++; if (list) printf ("  CC %3d  (none: %s)\n", cc, nar (pi.title).c_str ()); } continue; }
        if (!there || id != pi.id || !seen.insert (id).second) { wrong++; continue; }
        mapped++; if (list) printf ("  CC %3d  page %d knob %d  %s\n", cc, place / 8 + 1, place % 8 + 1, nar (pi.title).c_str ());
        // move it as the host would, to both ends; the saved state must follow
        std::string a, b; for (double x : {0., 1.}) { e->setParamNormalized (id, x); int32 i, j; in.addParameterData (id, i)->addPoint (0, x, j); run (6); (x == 0 ? a : b) = state (); }
        static const std::set<std::string> action {"Kill", "Learn", "Clear"};      // these do something once and are not saved
        if (a == b && !action.count (nar (pi.title))) { dead++; printf ("  %s: CC %d (%s) changes nothing\n", name.c_str (), cc, nar (pi.title).c_str ()); }
    }
    printf ("%-5s %-28s %3d knobs by CC, %d without (of %d parameters)%s%s\n", wrong || dead || !mapped ? "FAIL" : "ok", name.c_str (), mapped, skipped, e->getParameterCount (), extra.empty () ? "" : " | also", extra.c_str ());
    p->setProcessing (false); c->setActive (false); c->terminate (); return wrong || dead || !mapped;
}
