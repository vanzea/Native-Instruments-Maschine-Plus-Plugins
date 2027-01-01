// Gloed - dub chord synthesizer, VST3 instrument (headless: no window).
//
// WHAT THIS FILE IS
// gloed_engine.h plays the chords and knows nothing about VST. This file wraps it as a plug-in: it declares
// the knobs, receives their values, reads tempo and position from the host, passes on MIDI notes, and saves
// the settings with the project. SingleComponentEffect is the SDK class that puts the audio processor and
// the parameter controller into one object.
//
// THE PATCH KNOB
// Patch sets most other knobs. It leaves alone what belongs to your song or to the moment: Pattern, Root,
// Volume, Seed, Learn, Clear and Clock.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "base/source/fstreamer.h"
#include "gloed_engine.h"
#include <atomic>
#include <cstdio>
#include <memory>
#include <string>
#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace gloed;

#define GLOED_VERSION "1.3.0"
static const FUID kGloedUID (0x6A0D93F1, 0xB27C4E58, 0x9148E5AC, 0x37D2F06B);
// A parameter's id is its place in kDefs. An id must never change meaning between versions, because
// projects refer to it.
static const uint32 kStateVersion = 3;

static double defaultOf (int id) { static const struct T { double v[kNumParams]; T () { patchValues (0, v); for (int i = 0; i < kNumParams; i++) v[i] = toNorm (i, v[i]); } } t; return t.v[id]; }

// What the display shows for a knob position.
static std::string textOf (int id, double n)
{
    const Def& d = kDefs[id]; const double v = toPlain (id, n); char s[40]; const std::string u = d.unit;
    if (id == pPatch) return kPatches[(int)v].name;
    if (d.curve == LIST) { size_t at = 0; for (int i = 0; i < (int)v; i++) at = u.find ('|', at) + 1; return u.substr (at, u.find ('|', at) - at); }
    // note names as Maschine writes them: 60 = C3
    if (id == pHits && v < .5) return "Auto";
    if (id == pRoot) { static const char* const nm[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"}; snprintf (s, sizeof (s), "%s%d", nm[(int)v % 12], (int)v / 12 - 2); return s; }
    if (id == pVolume && v <= -39.9) return "Off";
    if (id == pLfoRate) { snprintf (s, sizeof (s), "%.2f Hz", v); return s; }
    if (id == pGate || id == pPumpShape || id == pEnvAmt || id == pLfoDepth) { snprintf (s, sizeof (s), "%.1f %s", v, d.unit); return s; }
    if (u == "Hz" && v >= 1000) { snprintf (s, sizeof (s), "%.1f kHz", v / 1000); return s; }
    if (d.curve == INT) snprintf (s, sizeof (s), "%.0f", v);
    else if (u == "s") { if (v < .01) snprintf (s, sizeof (s), "%.1f ms", v * 1000); else if (v < 1) snprintf (s, sizeof (s), "%.0f ms", v * 1000); else snprintf (s, sizeof (s), "%.2f s", v); }
    else if (u.empty ()) snprintf (s, sizeof (s), "%+.0f", std::fabs (v) < .5 ? 0.0 : v);
    else if (u == "st" || u == "dB") snprintf (s, sizeof (s), "%+.1f %s", v, d.unit);
    else snprintf (s, sizeof (s), "%.0f %s", v, d.unit);
    return s;
}

class Knob : public Parameter
{
public:
    explicit Knob (int id)
    {
        UString (info.title, 128).fromAscii (kDefs[id].name);
        info.id = (ParamID)id; info.flags = ParameterInfo::kCanAutomate | (kDefs[id].curve == LIST ? ParameterInfo::kIsList : 0);
        // whole numbers and lists have real steps, so that one click of an encoder is one step
        info.stepCount = kDefs[id].curve == LIST || kDefs[id].curve == INT ? (int32)(kDefs[id].hi - kDefs[id].lo) : 0;
        info.defaultNormalizedValue = valueNormalized = defaultOf (id);
    }
    void toString (ParamValue n, String128 out) const SMTG_OVERRIDE { UString (out, 128).fromAscii (textOf ((int)info.id, n).c_str ()); }
    bool fromString (const TChar*, ParamValue&) const SMTG_OVERRIDE { return false; }      // typing a value isn't supported
};

class Gloed : public SingleComponentEffect, public IMidiMapping
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Gloed); }
    Gloed () : engine (new Engine)
    {
        for (int i = 0; i < kNumParams; i++) val[i] = defaultOf (i);
        processContextRequirements.needTempo ().needProjectTimeMusic ().needTransportState ().needTimeSignature ();
    }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        const tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        addEventInput (STR16 ("Event In"), 1);
        for (int i = 0; i < kNumParams; i++) parameters.addParameter (new Knob (i));
        return kResultOk;
    }
    // MIDI controllers move the knobs: page 1 is CC 12 to 19, and so on. The whole list is in midi_cc.h.
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE { return midicc::find (parameters, bus, cc, id); }
    OBJ_METHODS (Gloed, SingleComponentEffect)
    DEFINE_INTERFACES
        DEF_INTERFACE (IMidiMapping)
    END_DEFINE_INTERFACES (SingleComponentEffect)
    REFCOUNT_METHODS (SingleComponentEffect)

    // Only "no input, one stereo output" is supported; 32-bit float audio only.
    tresult PLUGIN_API setBusArrangements (SpeakerArrangement*, int32 numIns, SpeakerArrangement* outputs, int32 numOuts) SMTG_OVERRIDE
    {
        return numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kStereo ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API canProcessSampleSize (int32 s) SMTG_OVERRIDE { return s == kSample32 ? kResultTrue : kResultFalse; }
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return kInfiniteTail; }      // the echo can go on for very long
    tresult PLUGIN_API setupProcessing (ProcessSetup& setup) SMTG_OVERRIDE { engine->setSampleRate (setup.sampleRate); return SingleComponentEffect::setupProcessing (setup); }
    tresult PLUGIN_API setActive (TBool state) SMTG_OVERRIDE { if (state) { applyParams (); engine->setSampleRate (processSetup.sampleRate); } return kResultOk; }
    tresult PLUGIN_API setProcessing (TBool) SMTG_OVERRIDE { return kResultOk; }

    static int patchIndex (double n) { return (int)toPlain (pPatch, n); }
    void takePatch (int g) { loaded = g; double v[kNumParams]; patchValues (g, v); for (int i = 0; i < kNumParams; i++) if (inPatch (i)) val[i] = toNorm (i, v[i]); }
    void applyParams () { for (int i = 0; i < kNumParams; i++) engine->p[i] = toPlain (i, val[i]); }

    // The audio callback: called by the host for every block of samples.
    tresult PLUGIN_API process (ProcessData& data) SMTG_OVERRIDE
    {
        // 1. Knob movements since the last block (the last point of each queue is used). Patch goes first:
        //    other knobs in the same block then win over it.
        if (IParameterChanges* pc = data.inputParameterChanges) {
            const int32 n = pc->getParameterCount ();
            for (int pass = 0; pass < 2; pass++)
                for (int32 i = 0; i < n; i++) {
                    IParamValueQueue* q = pc->getParameterData (i); if (!q) continue;
                    const ParamID id = q->getParameterId (); const int32 pts = q->getPointCount (); int32 off; ParamValue v;
                    if (id >= (ParamID)kNumParams || (id == pPatch) != (pass == 0) || pts < 1 || q->getPoint (pts - 1, off, v) != kResultTrue) continue;
                    val[id] = v;
                    if (id == pPatch && patchIndex (v) != audioPatch) {
                        audioPatch = patchIndex (v);
                        if (loaded != audioPatch) takePatch (audioPatch);      // unless setParamNormalized below was first
                        announce = true;
                    }
                }
        }
        // 2. Tell the host about the knobs a patch moved.
        if (announce.exchange (false) && data.outputParameterChanges)
            for (int i = 0; i < kNumParams; i++) if (inPatch (i)) { int32 qi, pi; if (IParamValueQueue* q = data.outputParameterChanges->addParameterData ((ParamID)i, qi)) q->addPoint (0, val[i], pi); }
        applyParams ();
        // 3. MIDI notes. A note-on with velocity 0 counts as a note-off.
        if (IEventList* ev = data.inputEvents)
            for (int32 i = 0, n = ev->getEventCount (); i < n; i++) {
                Event e; if (ev->getEvent (i, e) != kResultOk) continue;
                if (e.type == Event::kNoteOnEvent && e.noteOn.velocity > 0.f) engine->noteOn (e.noteOn.pitch, e.noteOn.velocity, e.sampleOffset);
                else if (e.type == Event::kNoteOnEvent) engine->noteOff (e.noteOn.pitch, e.sampleOffset);
                else if (e.type == Event::kNoteOffEvent) engine->noteOff (e.noteOff.pitch, e.sampleOffset);
            }
        if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 2 || !data.outputs[0].channelBuffers32) return kResultOk;
        // 4. Tempo, bar length and position.
        bool playing = false; double ppq = 0, tempo = 120; int num = 4, den = 4;
        if (ProcessContext* c = data.processContext) {
            if (c->state & ProcessContext::kTempoValid) tempo = c->tempo;
            if (c->state & ProcessContext::kTimeSigValid) { num = c->timeSigNumerator; den = c->timeSigDenominator; }
            if ((c->state & ProcessContext::kPlaying) && (c->state & ProcessContext::kProjectTimeMusicValid)) { playing = true; ppq = c->projectTimeMusic; }
        }
        // 5. Render.
#if defined(__SSE2__)
        // Numbers too small to hear count as zero, or they would slow the processor down.
        const unsigned int csr = _mm_getcsr (); _mm_setcsr (csr | 0x8040);
#endif
        engine->process (data.outputs[0].channelBuffers32[0], data.outputs[0].channelBuffers32[1], data.numSamples, playing, ppq, tempo, num, den);
#if defined(__SSE2__)
        _mm_setcsr (csr);
#endif
        data.outputs[0].silenceFlags = 0;
        return kResultOk;
    }

    // ---- state: version, number of values, every normalized value, then the learned chord
    tresult PLUGIN_API setState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian); uint32 version = 0, count = 0;
        if (!s.readInt32u (version) || !s.readInt32u (count)) return kResultFalse;
        if (version < 1 || version > kStateVersion || count != (uint32)kNumParams) return kResultOk;      // another layout: keep defaults
        double v[kNumParams]; for (double& x : v) { if (!s.readDouble (x)) return kResultFalse; x = x >= 0 && x <= 1 ? x : 0; }
        if (version <= 2) v[pRhythm] = toNorm (pRhythm, std::floor (v[pRhythm] * 9 + .5));      // before 1.2 there were ten rhythms
        if (version == 1) {      // made with 1.0: ten patches, and Hits was 1 to 8 per bar and only for Generated
            v[pPatch] = toNorm (pPatch, std::floor (v[pPatch] * 9 + .5));
            const double perBar = 1 + std::floor (v[pHits] * 7 + .5); const int bars = Pattern::bars ((int)toPlain (pLength, v[pLength]));
            v[pHits] = toPlain (pRhythm, v[pRhythm]) < .5 ? toNorm (pHits, std::min (kDefs[pHits].hi, perBar * bars)) : 0;
        }
        int32 n = 0, iv[4] = {}; bool ok = s.readInt32 (n) && n >= 1 && n <= 4; for (int32& x : iv) ok = ok && s.readInt32 (x) && x >= 0 && x <= 127;
        if (ok) { for (int i = 0; i < 4; i++) engine->learned[i] = iv[i]; engine->learnedCount = n; }
        loaded = audioPatch = controlPatch = patchIndex (v[pPatch]);                         // restoring is not choosing a patch
        for (int i = 0; i < kNumParams; i++) setParamNormalized ((ParamID)i, v[i]);
        return kResultOk;
    }
    tresult PLUGIN_API getState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian); s.writeInt32u (kStateVersion); s.writeInt32u (kNumParams);
        for (int i = 0; i < kNumParams; i++) s.writeDouble (i == pLearn || i == pClear ? 0.0 : val[i]);      // the tools are not saved
        s.writeInt32 (engine->learnedCount); for (int x : engine->learned) s.writeInt32 (x);
        return kResultOk;
    }
    // The host sets a value through the controller interface (its knobs, not the audio thread).
    tresult PLUGIN_API setParamNormalized (ParamID tag, ParamValue value) SMTG_OVERRIDE
    {
        if (tag < (ParamID)kNumParams) val[tag] = value;
        const tresult res = SingleComponentEffect::setParamNormalized (tag, value);
        if (tag == pPatch && patchIndex (value) != controlPatch) {
            controlPatch = patchIndex (value);
            if (loaded != controlPatch) takePatch (controlPatch);                          // unless process() was first
            for (int i = 0; i < kNumParams; i++) if (inPatch (i)) SingleComponentEffect::setParamNormalized ((ParamID)i, val[i]);
            if (componentHandler) componentHandler->restartComponent (kParamValuesChanged);
        }
        return res;
    }
private:
    std::unique_ptr<Engine> engine;        // some megabytes of echo memory
    double val[kNumParams];                // current normalized value of every parameter
    // A host may report a patch change on the audio side, on the controller side, or on both. Each side
    // remembers what it last saw; "loaded" is the patch whose values were last put into val[].
    std::atomic<int> audioPatch {0}, controlPatch {0}, loaded {0};
    std::atomic<bool> announce {false};
};

// The plug-in factory: what the host reads when it scans the file.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kGloedUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Gloed - Dub Chords", 0,
                PlugType::kInstrumentSynth, GLOED_VERSION, kVstVersionString, Gloed::createInstance)
END_FACTORY
