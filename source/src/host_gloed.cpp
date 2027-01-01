// Tests Gloed through its VST3 interface: knob pages, patches, looping one bar as Maschine does, notes,
// Learn, and saving.   host_gloed <bundle.vst3>
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/processdata.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "gloed_engine.h"
#include <cstdio>
#include <memory>
#include <string>
using namespace Steinberg; using namespace Steinberg::Vst; using namespace gloed;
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
    { Inst a (m, h); const int n = a.ctrl->getParameterCount (); bool ok = true; for (int i = 0; i < n; i++) { ParameterInfo pi; a.ctrl->getParameterInfo (i, pi); ok &= (int)pi.id == i; if (i % 8 == 0) printf ("\n  page %d:", i / 8 + 1); printf (" %s=%s |", narrow (pi.title).c_str (), a.show ((int)pi.id).c_str ()); } printf ("\n"); check (ok && n == kNumParams && n == 56, "56 parameters on 7 pages"); }
    { double worst = -999; for (int g = 0; g < kNumPatches; g++) { Inst a (m, h); a.both (pPatch, toNorm (pPatch, g)); a.both (pCrackle, 0); a.both (pHiss, 0); a.ctx.state &= ~ProcessContext::kPlaying; a.run (); a.ctx.state |= ProcessContext::kPlaying; auto e = std::make_unique<Engine> (); double v[kNumParams]; patchValues (g, v); for (int i = 0; i < kNumParams; i++) e->p[i] = toPlain (i, toNorm (i, v[i])); e->p[pHiss] = e->p[pCrackle] = 0; double al, lo; a.level (4000, al, lo); float L[128], R[128]; double s = 0, at = 0; for (int b = 0; b < 4000; b++) { e->process (L, R, 128, true, at, 122); at += 128 * 122 / 60. / 48000; for (float x : L) s += x * x; } const double en = 10 * std::log10 (s / 4000 / 128 + 1e-14); worst = std::max (worst, std::fabs (al - en)); } printf ("  largest difference in level %.2f dB\n", worst); check (worst < 1.5, "every patch through VST3 is as loud as in the engine"); }
    { Inst a (m, h); a.both (pRoot, toNorm (pRoot, 36)); a.both (pSeed, .5); a.both (pVolume, .6); a.both (pPattern, 0); a.run (); a.both (pPatch, toNorm (pPatch, 1)); const int told = a.run (); printf ("  root %s, chord %s, filter %s, echo %s, %d knobs told\n", a.show (pRoot).c_str (), a.show (pChord).c_str (), a.show (pFilter).c_str (), a.show (pTime).c_str (), told); check (a.show (pRoot) == "C1" && a.show (pPattern) == "Off" && a.show (pChord) == "Minor 7" && a.show (pFilter) == "Band-pass" && a.show (pTime) == "3/8" && std::fabs (a.ctrl->getParamNormalized (pVolume) - .6) < 1e-9 && told > 40, "a patch moves the shown knobs, but keeps Pattern, Root, Seed and Volume"); }
    { Inst a (m, h), b (m, h); b.loop = 4; double p, q, r, s; a.level (6000, p, q); b.level (6000, r, s); check (std::fabs (p - r) < 1.5, "looping one bar, as Maschine does, plays on normally"); }
    { Inst a (m, h); a.ctx.state &= ~ProcessContext::kPlaying; double p, q, r, s; a.level (200, p, q); a.key (45, true); a.level (60, r, s); a.key (45, false); a.run (); a.both (pClear, 1); double t, u; a.level (400, t, u); a.level (100, t, u); printf ("  stopped %.0f dB, key %.0f dB, after release and Clear %.0f dB\n", p, r, t); check (p < -120 && r > -40 && t < -60, "silent while stopped; a key plays a chord"); }
    { Inst a (m, h); a.both (pPattern, 0); a.both (pLearn, 1); a.run (); for (int n : {48, 52, 55, 59}) a.key (n, true); a.run (); for (int n : {48, 52, 55, 59}) a.key (n, false); a.both (pLearn, 0); a.both (pChord, 1); a.both (pPatch, toNorm (pPatch, 5)); a.run (); a.both (pCutoff, .7); a.both (pChord, 1); a.run (); MemoryStream st; a.comp->getState (&st); Inst b (m, h); st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); MemoryStream s2; b.comp->getState (&s2); b.run (); bool ok = st.getSize () == s2.getSize () && !memcmp (st.getData (), s2.getData (), st.getSize ()); int32 iv[5]; memcpy (iv, st.getData () + st.getSize () - 20, 20); printf ("  chord %s: %d notes, %d %d %d %d\n", b.show (pChord).c_str (), iv[0], iv[1], iv[2], iv[3], iv[4]); check (ok && b.show (pChord) == "Learned" && b.show (pPatch) == "Under water" && iv[0] == 4 && iv[1] == 0 && iv[2] == 4 && iv[3] == 7 && iv[4] == 11, "a saved project comes back the same, the learned chord included"); }
    if (argc > 2) { // settings saved by version 1.0 (second argument: that build) must open the same
        auto o = VST3::Hosting::Module::create (argv[2], error); bool ok = o != nullptr; double worst = -999;
        struct Case { double patch, rhythm, length, hits; const char* want; }; static const Case cs[] = {{1, 1, 0, 3, "Auto"}, {5, 0, 0, 5, "5"}, {7, 0, 2, 4, "12"}, {9, 0, 5, 1, "8"}, {3, 9, 3, 8, "Auto"}};
        for (const Case& c : cs) {
            Inst a (o, h); a.ctx.state &= ~ProcessContext::kPlaying; a.both (pPatch, c.patch / 9); a.run (); a.both (pRhythm, c.rhythm / 9); a.both (pLength, toNorm (pLength, c.length)); a.both (pHits, (c.hits - 1) / 7); a.both (pVary, .4); a.both (pHiss, 0); a.both (pCrackle, 0); a.run ();
            MemoryStream st; a.comp->getState (&st); Inst b (m, h); b.ctx.state &= ~ProcessContext::kPlaying; st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); b.run (); b.run ();
            const bool right = b.show (pPatch) == kPatches[(int)c.patch].name && b.show (pHits) == c.want && toPlain (pRhythm, b.ctrl->getParamNormalized (pRhythm)) == c.rhythm && std::fabs (b.ctrl->getParamNormalized (pCutoff) - a.ctrl->getParamNormalized (pCutoff)) < 1e-9; if (!right) printf ("  patch %s, hits %s, wanted %s\n", b.show (pPatch).c_str (), b.show (pHits).c_str (), c.want); ok &= right;
            a.ppq = b.ppq = 0; a.ctx.state |= ProcessContext::kPlaying; b.ctx.state |= ProcessContext::kPlaying; double er = 0, s = 1e-20; for (int k = 0; k < 6000; k++) { a.run (); b.run (); for (int i = 0; i < 128; i++) { const double x = a.data.outputs[0].channelBuffers32[0][i], y = b.data.outputs[0].channelBuffers32[0][i]; er += (x - y) * (x - y); s += x * x; } } worst = std::max (worst, 10 * std::log10 (er / s + 1e-20));
        }
        printf ("  largest difference in sound %.0f dB\n", worst); check (ok && worst < -60, "projects saved with version 1.0 open with the same patch, pattern and sound");
    }
    if (argc > 3) { // settings saved by version 1.1 (third argument: that build) must open the same
        auto o = VST3::Hosting::Module::create (argv[3], error); bool ok = o != nullptr; double worst = -999;
        struct Case { double patch, rhythm, length, hits; const char* want; }; static const Case cs[] = {{0, 1, 5, 1, "1"}, {12, 0, 0, 5, "5"}, {19, 6, 2, 7, "7"}, {9, 0, 5, 32, "32"}, {3, 9, 3, 0, "Auto"}};
        for (const Case& c : cs) {
            Inst a (o, h); a.ctx.state &= ~ProcessContext::kPlaying; a.both (pPatch, c.patch / 19); a.run (); a.both (pRhythm, c.rhythm / 9); a.both (pLength, toNorm (pLength, c.length)); a.both (pHits, c.hits / 32); a.both (pVary, .4); a.both (pHiss, 0); a.both (pCrackle, 0); a.run ();
            MemoryStream st; a.comp->getState (&st); Inst b (m, h); b.ctx.state &= ~ProcessContext::kPlaying; st.seek (0, IBStream::kIBSeekSet, nullptr); b.comp->setState (&st); b.run (); b.run ();
            const bool right = b.show (pPatch) == kPatches[(int)c.patch].name && b.show (pHits) == c.want && toPlain (pRhythm, b.ctrl->getParamNormalized (pRhythm)) == c.rhythm && std::fabs (b.ctrl->getParamNormalized (pCutoff) - a.ctrl->getParamNormalized (pCutoff)) < 1e-9; if (!right) printf ("  patch %s, hits %s, wanted %s\n", b.show (pPatch).c_str (), b.show (pHits).c_str (), c.want); ok &= right;
            a.ppq = b.ppq = 0; a.ctx.state |= ProcessContext::kPlaying; b.ctx.state |= ProcessContext::kPlaying; double er = 0, s = 1e-20; for (int k = 0; k < 6000; k++) { a.run (); b.run (); for (int i = 0; i < 128; i++) { const double x = a.data.outputs[0].channelBuffers32[0][i], y = b.data.outputs[0].channelBuffers32[0][i]; er += (x - y) * (x - y); s += x * x; } } worst = std::max (worst, 10 * std::log10 (er / s + 1e-20));
        }
        printf ("  largest difference in sound %.0f dB\n", worst); check (ok && worst < -60, "projects saved with version 1.1 open with the same patch, pattern and sound");
    }
    printf ("%s\n", bad ? "FAILED" : "all passed"); return bad;
}
