// Minimal VST3 host for instruments that are played with notes (Zwaar): loads the bundle, sends
// MIDI note-ons and note-offs as VST3 events, optionally sets parameters, and writes a WAV file.
//
//   host_notes <bundle.vst3> <out.wav> [paramId=value ...]
//
// The note list is fixed below (a slow bass line around D1). Parameter values are normalized 0..1
// and are sent in the first processing block, the way a host sends knob movements.
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
#include <string>
using namespace Steinberg; using namespace Steinberg::Vst;
struct Note { double start, len; int note; float vel; };
int main (int argc, char** argv) {
    if (argc < 3) { printf ("usage: host_notes bundle.vst3 out.wav [id=value ...]\n"); return 1; }
    std::string err;
    auto mod = VST3::Hosting::Module::create (argv[1], err);
    if (!mod) { printf ("load failed: %s\n", err.c_str ()); return 1; }
    HostApplication host;
    IPtr<IComponent> comp;
    for (auto& ci : mod->getFactory ().classInfos ())
        if (ci.category () == kVstAudioEffectClass) { comp = mod->getFactory ().createInstance<IComponent> (ci.ID ()); printf ("class %s, vendor %s, version %s, sub-categories %s\n", ci.name ().c_str (), ci.vendor ().c_str (), ci.version ().c_str (), ci.subCategoriesString ().c_str ()); }
    if (!comp || comp->initialize (&host) != kResultOk) { printf ("init failed\n"); return 1; }
    FUnknownPtr<IAudioProcessor> proc (comp); FUnknownPtr<IEditController> ctrl (comp);
    printf ("params: %d\n", ctrl ? ctrl->getParameterCount () : -1);
    const double sr = 48000; const int block = 256;
    ProcessSetup setup {kRealtime, kSample32, block, sr};
    proc->setupProcessing (setup); comp->activateBus (kAudio, kOutput, 0, true); comp->activateBus (kEvent, kInput, 0, true);
    comp->setActive (true); proc->setProcessing (true);
    HostProcessData data; data.prepare (*comp, block, kSample32); data.numSamples = block;
    ProcessContext ctx {}; data.processContext = &ctx;
    ParameterChanges changes; data.inputParameterChanges = &changes;
    EventList events; data.inputEvents = &events;
    // the same line the offline engine test plays
    std::vector<Note> notes = {{0.0, 1.4, 26, 0.9f}, {1.3, 0.7, 29, 0.8f}, {2.0, 1.2, 24, 0.9f}, {3.3, 0.5, 26, 1.0f}, {3.85, 0.3, 38, 0.8f}, {4.2, 1.6, 26, 0.9f}, {6.0, 1.5, 21, 1.0f}};
    const double seconds = 9.0;
    std::vector<float> L, R; long long pos = 0; const long long total = (long long)(seconds * sr); double peak = 0; bool nan = false; bool first = true;
    while (pos < total) {
        changes.clearQueue (); events.clear ();
        if (first) {   // parameter values from the command line
            for (int i = 3; i < argc; i++) { int id; double v; if (sscanf (argv[i], "%d=%lf", &id, &v) == 2) { int32 idx, pi; if (auto* q = changes.addParameterData ((ParamID)id, idx)) q->addPoint (0, v, pi); printf ("param %d -> %g\n", id, v); } }
            first = false;
        }
        for (auto& nt : notes) {
            long long a = (long long)(nt.start * sr), b = (long long)((nt.start + nt.len) * sr);
            if (a >= pos && a < pos + block) { Event e {}; e.type = Event::kNoteOnEvent; e.sampleOffset = (int32)(a - pos); e.noteOn.pitch = (int16)nt.note; e.noteOn.velocity = nt.vel; e.noteOn.noteId = -1; events.addEvent (e); }
            if (b >= pos && b < pos + block) { Event e {}; e.type = Event::kNoteOffEvent; e.sampleOffset = (int32)(b - pos); e.noteOff.pitch = (int16)nt.note; e.noteOff.noteId = -1; events.addEvent (e); }
        }
        ctx.state = ProcessContext::kPlaying | ProcessContext::kTempoValid; ctx.tempo = 78; ctx.sampleRate = sr; ctx.projectTimeSamples = pos;
        proc->process (data);
        for (int k = 0; k < block; k++) { float l = data.outputs[0].channelBuffers32[0][k], r = data.outputs[0].channelBuffers32[1][k]; L.push_back (l); R.push_back (r); peak = std::max (peak, (double)std::max (std::fabs (l), std::fabs (r))); if (l != l || r != r) nan = true; }
        pos += block;
    }
    double tail = 0; for (size_t i = L.size () - (size_t)(0.2 * sr); i < L.size (); i++) tail = std::max (tail, (double)std::fabs (L[i]));
    printf ("peak %.3f, level in the last 0.2 s %.5f, frames %zu%s\n", peak, tail, L.size (), nan ? ", NAN!" : "");
    FILE* f = fopen (argv[2], "wb"); uint32_t n = (uint32_t)L.size (), bytes = n * 4, v32; uint16_t v16;
    fwrite ("RIFF", 1, 4, f); v32 = 36 + bytes; fwrite (&v32, 4, 1, f); fwrite ("WAVEfmt ", 1, 8, f); v32 = 16; fwrite (&v32, 4, 1, f); v16 = 1; fwrite (&v16, 2, 1, f); v16 = 2; fwrite (&v16, 2, 1, f);
    v32 = (uint32_t)sr; fwrite (&v32, 4, 1, f); v32 = (uint32_t)sr * 4; fwrite (&v32, 4, 1, f); v16 = 4; fwrite (&v16, 2, 1, f); v16 = 16; fwrite (&v16, 2, 1, f); fwrite ("data", 1, 4, f); fwrite (&bytes, 4, 1, f);
    for (uint32_t i = 0; i < n; i++) { int16_t a = (int16_t)(std::max (-1.f, std::min (1.f, L[i])) * 32767), b = (int16_t)(std::max (-1.f, std::min (1.f, R[i])) * 32767); fwrite (&a, 2, 1, f); fwrite (&b, 2, 1, f); }
    fclose (f);
    proc->setProcessing (false); comp->setActive (false); comp->terminate ();
    return 0;
}
