// Tests Kelder through its VST3 interface: knob pages, grooves, the Kick switch, looping one bar as Maschine
// does, notes, and saving.   host_kelder <bundle.vst3>
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "kelder_engine.h"
#include <cstdio>
#include <memory>
#include <string>
using namespace Steinberg; using namespace Steinberg::Vst; using namespace kelder;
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
    std::string show (int id) { String128 s; ctrl->getParamStringByValue ((ParamID)id, ctrl->getParamNormalized ((ParamID)id), s); return narrow (s); }
};
int main (int argc, char** argv) {
    if (argc < 2) return 1;
    std::string error; auto m = VST3::Hosting::Module::create (argv[1], error); if (!m) { printf ("load failed: %s\n", error.c_str ()); return 1; }
    HostApplication h; for (auto& ci : m->getFactory ().classInfos ()) printf ("class %s, vendor %s, version %s\n", ci.name ().c_str (), ci.vendor ().c_str (), ci.version ().c_str ());
    { Inst a (m, h); const int n = a.ctrl->getParameterCount (); for (int i = 0; i < n; i++) { ParameterInfo pi; a.ctrl->getParameterInfo (i, pi); if (i % 8 == 0) printf ("\n  page %2d:", i / 8 + 1); printf (" %s=%s |", narrow (pi.title).c_str (), a.show ((int)pi.id).c_str ()); } printf ("\n"); { bool ok = true; for (int i = 0; i < n; i++) { ParameterInfo pi; a.ctrl->getParameterInfo (i, pi); ok &= (int)pi.id == kOrder[i]; } bool seen[kNumParams] = {}; for (int id : kOrder) seen[id] = true; for (bool x : seen) ok &= x; check (ok, "every knob appears once"); } check (n == kNumParams && n == 141, "141 parameters on 18 pages"); }
    { double worst = -999; for (int g = 0; g < kNumGrooves; g++) { Inst a (m, h); a.both (pGroove, toNorm (pGroove, g)); a.both (pDrift, 0); a.both (pDust, 0); auto e = std::make_unique<Engine> (); double v[kNumParams]; grooveValues (g, v); for (int i = 0; i < kNumParams; i++) e->p[i] = toPlain (i, toNorm (i, v[i])); e->p[pDrift] = e->p[pDust] = 0; float L[128], R[128]; double er = 0, s = 1e-20; for (int b = 0; b < 3000; b++) { const double at = a.ppq; a.run (); e->process (L, R, 128, true, at, 122); for (int i = 0; i < 128; i++) { const double d = a.data.outputs[0].channelBuffers32[0][i] - L[i]; er += d * d; s += L[i] * L[i]; } } worst = std::max (worst, 10 * std::log10 (er / s + 1e-20)); } printf ("  worst difference %.0f dB\n", worst); check (worst < -60, "every groove through VST3 sounds like the engine"); }
    { Inst a (m, h); double x[3], l[3]; for (int k = 0; k < 3; k++) { a.both (pKick, k / 2.); double p, q; a.level (400, p, q); a.level (1500, x[k], l[k]); } printf ("  On %.1f / %.0f dB, Mute %.1f / %.0f, Ghost %.1f / %.0f (all / below 100 Hz)\n", x[0], l[0], x[1], l[1], x[2], l[2]); check (l[0] - l[1] > 30 && l[0] - l[2] > 30, "the Kick switch mutes the kick while playing"); }
    { Inst a (m, h); a.both (pKick, .5); a.both (pSeed, .5); a.both (pVolume, .6); a.run (); a.both (pGroove, toNorm (pGroove, 3)); const int told = a.run (); check (a.show (pKick) == "Mute" && a.show (pSeed) != "1" && std::fabs (a.ctrl->getParamNormalized (pVolume) - .6) < 1e-9 && a.show (pLevel + CLAP) == "65 %" && a.show (pHits + CONGA) == "5" && told > 110, "a groove moves the shown knobs, but keeps the kick muted, Seed and Volume"); }
    { Inst a (m, h), b (m, h); b.loop = 4; double p, q, r, s; a.level (3000, p, q); b.level (3000, r, s); check (std::fabs (p - r) < 1.5, "looping one bar, as Maschine does, plays on normally"); }
    { Inst a (m, h); a.ctx.state &= ~ProcessContext::kPlaying; double p, q; a.level (200, p, q); Event e {}; e.type = Event::kNoteOnEvent; e.noteOn.pitch = 36 + CLAP; e.noteOn.velocity = 1; a.ev.addEvent (e); a.both (pLevel + CLAP, .7); double r, s; a.level (40, r, s); check (p < -120 && r > -45, "silent while stopped; a pad plays a voice"); }
    { Inst a (m, h); a.both (pGroove, toNorm (pGroove, 5)); a.both (pKick, 1); a.run (); a.both (pHits + RIM, toNorm (pHits, 7)); a.both (pFilter, .3); a.run (); MemoryStream st; a.comp->getState (&st); Inst b (m, h); st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); for (int i = 0; i < kNumParams; i++) b.knob (i, a.ctrl->getParamNormalized ((ParamID)i)); b.run (); bool ok = true; for (int i = 0; i < kNumParams; i++) ok &= a.ctrl->getParamNormalized ((ParamID)i) == b.ctrl->getParamNormalized ((ParamID)i); check (ok && b.show (pHits + RIM) == "7" && b.show (pKick) == "Ghost", "a saved project comes back the same"); }
    // a project saved with version 1.0.0 (second argument: that plug-in)
    if (argc > 2) { auto o = VST3::Hosting::Module::create (argv[2], error); if (!o) return 1; Inst a (o, h); a.knob (0, 11 / 13.); a.run (); a.knob (1, .5); a.knob (pHits + TIK, toNorm (pHits, 9)); a.knob (pDrift, 0); a.knob (pDust, 0); a.knob (pLevel + CHAT, 0); a.knob (pLevel + OHAT, 0); a.run (); MemoryStream st; a.comp->getState (&st); Inst b (m, h); st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); b.run (); const std::string g = b.show (pGroove);
      Inst c (o, h); st.seek (0, IBStream::kIBSeekSet, nullptr); c.comp->setState (&st); c.run (); double er = 0, s = 1e-20; for (int k = 0; k < 3000; k++) { b.run (); c.run (); for (int i = 0; i < 128; i++) { const double x = c.data.outputs[0].channelBuffers32[0][i], d = b.data.outputs[0].channelBuffers32[0][i] - x; er += d * d; s += x * x; } } printf ("  %s, KickMode %s, Tik hits %s, difference %.0f dB\n", g.c_str (), b.show (pKick).c_str (), b.show (pHits + TIK).c_str (), 10 * std::log10 (er / s + 1e-20)); check (g == "Rim in dub" && b.show (pKick) == "Mute" && b.show (pHits + TIK) == "9" && er / s < 1e-8, "a project saved with 1.0.0 opens and sounds the same"); }
    // projects made with 1.1 (third argument: that plug-in): every groove, with a few knobs turned, sounds the same sample for sample
    if (argc > 3) { auto o = VST3::Hosting::Module::create (argv[3], error); if (!o) return 1; bool names = true, sound = true; for (int g = 0; g < 16; g++) { Inst a (o, h); a.both (pGroove, g / 15.); a.run (); a.knob (pVary, .6); a.knob (pFill, .7); a.knob (pSeed, .3); a.knob (pDensity, .4 + g / 50.); a.run (); MemoryStream st; a.comp->getState (&st); Inst b (m, h), c (o, h); st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); st.seek (0, IBStream::kIBSeekSet, nullptr); c.comp->setState (&st); st.seek (0, IBStream::kIBSeekSet, nullptr); b.ctrl->setComponentState (&st); bool eq = true; for (int k = 0; k < 6000; k++) { b.run (); c.run (); for (int ch = 0; ch < 2; ch++) for (int i = 0; i < 128; i++) eq &= b.data.outputs[0].channelBuffers32[ch][i] == c.data.outputs[0].channelBuffers32[ch][i]; } sound &= eq; names &= b.show (pGroove) == kGrooves[g].name; if (!eq || !names) printf ("      %s: %s\n", kGrooves[g].name, b.show (pGroove).c_str ()); } check (names, "a 1.1 project shows the same groove"); check (sound, "and all 16 sound exactly the same, 16 seconds each"); }
    printf ("%s\n", bad ? "FAILED" : "all passed"); return bad;
}
