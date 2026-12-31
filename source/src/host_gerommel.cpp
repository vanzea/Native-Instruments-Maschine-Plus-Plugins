// Tests Gerommel through its VST3 interface: knob pages, presets, notes, looping one bar as Maschine does,
// and saving.   host_gerommel <bundle.vst3>
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "gerommel_player.h"
#include <cstdio>
#include <memory>
#include <string>
using namespace Steinberg; using namespace Steinberg::Vst; using namespace gerommel;
static int bad = 0; static void check (bool ok, const std::string& w) { printf ("%s  %s\n", ok ? "ok  " : "FAIL", w.c_str ()); if (!ok) bad++; }
static std::string narrow (const TChar* s) { std::string o; for (; *s; s++) o += *s < 128 ? (char)*s : '?'; return o; }
struct Inst {
    IPtr<IComponent> comp; FUnknownPtr<IAudioProcessor> proc {nullptr}; FUnknownPtr<IEditController> ctrl {nullptr}; HostProcessData data; ParameterChanges in, out; EventList ev; ProcessContext ctx {}; double ppq = 0, loop = 0;
    Inst (VST3::Hosting::Module::Ptr& m, HostApplication& h) {
        for (auto& ci : m->getFactory ().classInfos ()) if (ci.category () == kVstAudioEffectClass) comp = m->getFactory ().createInstance<IComponent> (ci.ID ());
        comp->initialize (&h); proc = FUnknownPtr<IAudioProcessor> (comp); ctrl = FUnknownPtr<IEditController> (comp);
        ProcessSetup s {kRealtime, kSample32, 128, 48000}; proc->setupProcessing (s); comp->activateBus (kAudio, kOutput, 0, true); comp->activateBus (kEvent, kInput, 0, true); comp->setActive (true); proc->setProcessing (true);
        data.prepare (*comp, 128, kSample32); data.numSamples = 128; data.processContext = &ctx; data.inputParameterChanges = &in; data.outputParameterChanges = &out; data.inputEvents = &ev;
        ctx.state = ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid | ProcessContext::kPlaying; ctx.tempo = 122;
    }
    ~Inst () { proc->setProcessing (false); comp->setActive (false); comp->terminate (); }
    void knob (int id, double v) { int32 a, b; if (auto* q = in.addParameterData ((ParamID)id, a)) q->addPoint (0, v, b); }
    void both (int id, double v) { ctrl->setParamNormalized ((ParamID)id, v); knob (id, v); }
    int run () { ctx.projectTimeMusic = ppq; out.clearQueue (); proc->process (data); in.clearQueue (); ev.clear (); if (ctx.state & ProcessContext::kPlaying) { ppq += 128 * 122 / 60. / 48000; if (loop > 0 && ppq >= loop) ppq -= loop; } return out.getParameterCount (); }
    // level and level below about 100 Hz, over some blocks
    void level (int blocks, double& all, double& low) { double s = 0, l = 0, z = 0, zz = 0; for (int b = 0; b < blocks; b++) { run (); for (int i = 0; i < 128; i++) { const double x = data.outputs[0].channelBuffers32[0][i]; s += x * x; z += (x - z) * .013; zz += (z - zz) * .013; l += zz * zz; } } all = 10 * std::log10 (s / blocks / 128 + 1e-14); low = 10 * std::log10 (l / blocks / 128 + 1e-14); }
    void key (int n, bool on) { Event e {}; if (on) { e.type = Event::kNoteOnEvent; e.noteOn.pitch = (int16)n; e.noteOn.velocity = .9f; } else { e.type = Event::kNoteOffEvent; e.noteOff.pitch = (int16)n; } ev.addEvent (e); }
    std::string show (int id) { String128 s; ctrl->getParamStringByValue ((ParamID)id, ctrl->getParamNormalized ((ParamID)id), s); return narrow (s); }
};
int main (int argc, char** argv) {
    if (argc < 2) return 1;
    std::string error; auto m = VST3::Hosting::Module::create (argv[1], error); if (!m) { printf ("load failed: %s\n", error.c_str ()); return 1; }
    HostApplication h; for (auto& ci : m->getFactory ().classInfos ()) printf ("class %s, vendor %s, version %s, %s\n", ci.name ().c_str (), ci.vendor ().c_str (), ci.version ().c_str (), ci.subCategoriesString ().c_str ());
    { Inst a (m, h); const int n = a.ctrl->getParameterCount (); bool ok = true; for (int i = 0; i < n; i++) { ParameterInfo pi; a.ctrl->getParameterInfo (i, pi); ok &= (int)pi.id == i; if (i % 8 == 0) printf ("\n  page %d:", i / 8 + 1); printf (" %s=%s |", narrow (pi.title).c_str (), a.show ((int)pi.id).c_str ()); } printf ("\n"); check (ok && n == kNumParams && n == 32, "32 parameters on 4 pages"); }
    { double worst = -999; for (int g = 0; g < kNumPresets; g++) { Inst a (m, h); a.both (pPreset, toNorm (pPreset, g)); a.both (pSeq, 1); auto e = std::make_unique<Player> (); double v[kNumParams]; presetValues (g, v); for (int i = 0; i < kNumParams; i++) e->e.p[i] = toPlain (i, toNorm (i, v[i])); e->e.p[pSeq] = 1; e->setSampleRate (48000); float L[128], R[128]; double er = 0, s = 1e-20; for (int b = 0; b < 3000; b++) { const double at = a.ppq; a.run (); e->process (L, R, 128, true, at, 122); for (int i = 0; i < 128; i++) { const double d = a.data.outputs[0].channelBuffers32[0][i] - L[i]; er += d * d; s += L[i] * L[i]; } } worst = std::max (worst, 10 * std::log10 (er / s + 1e-20)); } printf ("  largest difference %.0f dB\n", worst); check (worst < -90, "every preset through VST3 sounds like the engine"); }
    { Inst a (m, h); a.both (pSeq, 1); a.both (pDuckBy, 1); a.both (pVolume, .6); a.run (); a.both (pPreset, toNorm (pPreset, 5)); const int told = a.run (); printf ("  type %s, drive %s, pitch %s, %d knobs told\n", a.show (pType).c_str (), a.show (pDrive).c_str (), a.show (pPitch).c_str (), told); check (a.show (pType) == "Crunch" && a.show (pDrive) == "75 %" && a.show (pSeq) == "4 on floor" && a.show (pDuckBy) == "Kick" && std::fabs (a.ctrl->getParamNormalized (pVolume) - .6) < 1e-9 && told > 24, "a preset moves the shown knobs, but keeps Volume, Duck By and Kick Seq"); }
    { Inst a (m, h), b (m, h); a.both (pSeq, 1); b.both (pSeq, 1); b.loop = 4; double p, q, r, s; a.level (6000, p, q); b.level (6000, r, s); printf ("  %.2f and %.2f dB\n", p, r); check (std::fabs (p - r) < .3, "looping one bar, as Maschine does, sounds the same"); }
    { Inst a (m, h); double p, q, r, s; a.level (300, p, q); a.key (36, true); a.level (60, r, s); a.ctx.state &= ~ProcessContext::kPlaying; a.key (36, false); a.run (); double t, u; a.level (3000, t, u); a.level (100, t, u); printf ("  before %.0f dB, note %.0f dB, long after %.0f dB\n", p, r, t); check (p < -120 && r > -25 && t < -100, "silent without notes; a pad plays the kick"); }
    { Inst a (m, h); a.both (pPreset, toNorm (pPreset, 6)); a.both (pSeq, 1); a.run (); a.both (pCutoff, .7); a.both (pKeyTrack, 1); a.run (); MemoryStream st; a.comp->getState (&st); Inst b (m, h); st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); MemoryStream s2; b.comp->getState (&s2); b.run (); check (st.getSize () == s2.getSize () && !memcmp (st.getData (), s2.getData (), st.getSize ()) && b.show (pPreset) == "Acid throat" && std::fabs (b.ctrl->getParamNormalized (pCutoff) - .7) < 1e-9, "a saved project comes back the same"); }
    printf ("%s\n", bad ? "FAILED" : "all passed"); return bad;
}
