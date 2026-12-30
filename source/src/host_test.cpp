// Minimal VST3 host: loads the bundle, plays it with a running transport that loops 4 bars
// (as Maschine does), moves the Density macro half-way, and writes the result to a WAV file.
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <vector>
using namespace Steinberg; using namespace Steinberg::Vst;
int main (int argc, char** argv) {
    std::string err;
    auto mod = VST3::Hosting::Module::create (argv[1], err);
    if (!mod) { printf ("load failed: %s\n", err.c_str ()); return 1; }
    HostApplication host;
    IPtr<IComponent> comp;
    for (auto& ci : mod->getFactory ().classInfos ())
        if (ci.category () == kVstAudioEffectClass) { comp = mod->getFactory ().createInstance<IComponent> (ci.ID ()); printf ("class %s vendor %s\n", ci.name ().c_str (), ci.vendor ().c_str ()); }
    if (!comp || comp->initialize (&host) != kResultOk) { printf ("init failed\n"); return 1; }
    FUnknownPtr<IAudioProcessor> proc (comp); FUnknownPtr<IEditController> ctrl (comp);
    printf ("params: %d\n", ctrl ? ctrl->getParameterCount () : -1);
    const double sr = 48000; const int block = 256; const double tempo = argc > 3 ? atof (argv[3]) : 124;
    ProcessSetup setup {kRealtime, kSample32, block, sr};
    proc->setupProcessing (setup); comp->activateBus (kAudio, kOutput, 0, true); comp->activateBus (kEvent, kInput, 0, true);
    comp->setActive (true); proc->setProcessing (true);
    HostProcessData data; data.prepare (*comp, block, kSample32); data.numSamples = block;
    ProcessContext ctx {}; data.processContext = &ctx;
    ParameterChanges changes; data.inputParameterChanges = &changes;
    std::vector<float> L, R; double ppq = 0; const double pps = tempo / (60 * sr); long long smp = 0;
    const double total = 24 * 4.0; double played = 0; double peakStopped = 0, peak = 0;
    // 1 second with the transport stopped first
    for (int i = 0; i < (int)(sr / block); i++) { ctx.state = ProcessContext::kTempoValid; ctx.tempo = tempo; proc->process (data);
        for (int k = 0; k < block; k++) peakStopped = std::max (peakStopped, (double)std::fabs (data.outputs[0].channelBuffers32[0][k])); }
    while (played < total) {
        ctx.state = ProcessContext::kPlaying | ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid | ProcessContext::kTimeSigValid;
        ctx.tempo = tempo; ctx.projectTimeMusic = ppq; ctx.projectTimeSamples = smp; ctx.timeSigNumerator = 4; ctx.timeSigDenominator = 4; ctx.sampleRate = sr;
        changes.clearQueue ();
        if (played >= total / 2 && played < total / 2 + block * pps) { int32 idx; if (auto* q = changes.addParameterData (0, idx)) { int32 pi; q->addPoint (0, 0.95, pi); } printf ("density -> 0.95 at beat %.1f\n", played); }
        proc->process (data);
        for (int k = 0; k < block; k++) { L.push_back (data.outputs[0].channelBuffers32[0][k]); R.push_back (data.outputs[0].channelBuffers32[1][k]); peak = std::max (peak, (double)std::fabs (L.back ())); }
        ppq += block * pps; played += block * pps; smp += block; if (ppq >= 16.0) ppq -= 16.0;
    }
    printf ("peak while stopped %.4f, peak while playing %.3f, frames %zu\n", peakStopped, peak, L.size ());
    FILE* f = fopen (argv[2], "wb"); uint32_t n = (uint32_t)L.size (), bytes = n * 4, v32; uint16_t v16;
    fwrite ("RIFF", 1, 4, f); v32 = 36 + bytes; fwrite (&v32, 4, 1, f); fwrite ("WAVEfmt ", 1, 8, f); v32 = 16; fwrite (&v32, 4, 1, f); v16 = 1; fwrite (&v16, 2, 1, f); v16 = 2; fwrite (&v16, 2, 1, f);
    v32 = (uint32_t)sr; fwrite (&v32, 4, 1, f); v32 = (uint32_t)sr * 4; fwrite (&v32, 4, 1, f); v16 = 4; fwrite (&v16, 2, 1, f); v16 = 16; fwrite (&v16, 2, 1, f); fwrite ("data", 1, 4, f); fwrite (&bytes, 4, 1, f);
    for (uint32_t i = 0; i < n; i++) { int16_t a = (int16_t)(std::max (-1.f, std::min (1.f, L[i])) * 32767), b = (int16_t)(std::max (-1.f, std::min (1.f, R[i])) * 32767); fwrite (&a, 2, 1, f); fwrite (&b, 2, 1, f); }
    fclose (f);
    proc->setProcessing (false); comp->setActive (false); comp->terminate ();
    return 0;
}
