// Diep - monophonic bass synthesizer after the TR-808 bass drum, VST3 instrument (no editor window).
//
// WHAT THIS FILE IS
// diep_engine.h makes the sound and knows nothing about VST; the browser page (source/web/) runs that
// same file. This file wraps it as a VST3 plug-in: it declares the parameters the host shows as knobs,
// receives their values, forwards MIDI notes to the engine, and saves and restores the settings with
// the project. It uses SingleComponentEffect, the SDK class that puts the audio processor and the
// parameter controller into one object.
//
// THE PRESET KNOB
// Preset changes other parameters. The host has to hear about that, or its knobs would show old
// values. So a preset change is (1) applied to all values, (2) announced through the processor's
// outgoing parameter queue, and (3) announced with restartComponent. The sound is right even if a host
// ignores both. Loading a project never triggers it.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "base/source/fstreamer.h"
#include "diep_engine.h"
#include <atomic>
#include <cstdio>
#include <string>
#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace diep;

#define DIEP_VERSION "1.1.0"
static const FUID kDiepUID (0x9E2B70D4, 0x16C84FA3, 0xB05D7E19, 0x43AF68C2);

// Parameter ids: 0..23 are the engine's (diep::Id), 24 is Preset. An id must never change meaning
// between versions, or saved projects break.
static const int kPreset = kNumParams, kNumAll = kNumParams + 1;
static const uint32 kStateVersion = 1;

// The order in which the host shows them; Maschine makes pages of eight.
static const int kOrder[kNumAll] = {
    kPreset, pGate, pGlide, pAttack, pDecay, pSustain, pRelease, pVolume,                 // 1 note
    pPunch, pPunchTime, pSigh, pClick, pClickTone, pRetrig, pVelLevel, pVelPunch,         // 2 kick
    pDrive, pType, pDirt, pSquash, pBias, pEdge, pBite, pLock,                            // 3 dirt
    pTune,                                                                                // 4
};
static double defaultOf (int id) { return id == kPreset ? 0.0 : toNorm (id, kDefs[id].def); }
static void widen (const char* s, String128 out) { int k = 0; for (; s[k] && k < 127; k++) out[k] = (TChar)s[k]; out[k] = 0; }

// A knob with the engine's own range and curve.
class Knob : public Parameter
{
public:
    explicit Knob (int id)
    {
        String128 t, u; widen (kDefs[id].name, t); widen (kDefs[id].unit, u);
        UString (info.title, 128).assign (t); UString (info.units, 128).assign (u);
        info.id = id; info.flags = ParameterInfo::kCanAutomate; info.stepCount = 0;
        info.defaultNormalizedValue = valueNormalized = defaultOf (id);
    }
    void toString (ParamValue n, String128 out) const SMTG_OVERRIDE
    {
        const int id = info.id; const double v = diep::toPlain (id, n), a = std::fabs (v); char s[32];
        const bool percent = kDefs[id].unit[0] == '%', sec = kDefs[id].unit[0] == 's' && kDefs[id].unit[1] == 0;
        snprintf (s, sizeof (s), "%.*f", percent || a >= 99.95 ? 0 : sec && a < 9.995 ? 2 : 1, v); widen (s, out);
    }
    bool fromString (const TChar* text, ParamValue& n) const SMTG_OVERRIDE
    {
        double v; if (!UString (const_cast<TChar*> (text), 128).scanFloat (v)) return false;
        const Def& d = kDefs[info.id]; n = toNorm (info.id, std::min (d.hi, std::max (d.lo, v))); return true;
    }
    ParamValue toPlain (ParamValue n) const SMTG_OVERRIDE { return diep::toPlain (info.id, n); }
    ParamValue toNormalized (ParamValue v) const SMTG_OVERRIDE { return toNorm (info.id, v); }
};

class Diep : public SingleComponentEffect, public IMidiMapping
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Diep); }

    Diep () { for (int i = 0; i < kNumAll; i++) val[i] = defaultOf (i); }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        addEventInput (STR16 ("Event In"), 1);
        for (int id : kOrder) {
            if (id != kPreset && kDefs[id].curve != LIST) { parameters.addParameter (new Knob (id)); continue; }
            String128 t, item; widen (id == kPreset ? "Preset" : kDefs[id].name, t);
            auto* p = new StringListParameter (t, id, nullptr, ParameterInfo::kCanAutomate | ParameterInfo::kIsList);
            if (id == kPreset) for (const Preset& x : kPresets) { widen (x.name, item); p->appendString (item); }
            else {      // the choices are in the unit field, separated by |
                std::string all = kDefs[id].unit; size_t at = 0;
                while (at != std::string::npos) { const size_t bar = all.find ('|', at); widen (all.substr (at, bar == std::string::npos ? bar : bar - at).c_str (), item); p->appendString (item); at = bar == std::string::npos ? bar : bar + 1; }
            }
            p->getInfo ().defaultNormalizedValue = defaultOf (id); p->setNormalized (defaultOf (id));
            parameters.addParameter (p);
        }
        return kResultOk;
    }

    // MIDI controllers move the knobs: page 1 is CC 12 to 19, and so on. The whole list is in midi_cc.h.
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE { return midicc::find (parameters, bus, cc, id); }
    OBJ_METHODS (Diep, SingleComponentEffect)
    DEFINE_INTERFACES
        DEF_INTERFACE (IMidiMapping)
    END_DEFINE_INTERFACES (SingleComponentEffect)
    REFCOUNT_METHODS (SingleComponentEffect)

    // Only "no input, one stereo output" is supported; 32-bit float audio only.
    tresult PLUGIN_API setBusArrangements (SpeakerArrangement*, int32 numIns, SpeakerArrangement* outputs, int32 numOuts) SMTG_OVERRIDE
    {
        if (numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kStereo) return kResultTrue;
        return kResultFalse;
    }
    tresult PLUGIN_API canProcessSampleSize (int32 s) SMTG_OVERRIDE { return s == kSample32 ? kResultTrue : kResultFalse; }
    // The longest decay is 10 s for 60 dB; twice that is certainly silent.
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return (uint32) (20.0 * (processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000.0)); }
    tresult PLUGIN_API setupProcessing (ProcessSetup& setup) SMTG_OVERRIDE
    {
        engine.setSampleRate (setup.sampleRate);
        return SingleComponentEffect::setupProcessing (setup);
    }
    tresult PLUGIN_API setActive (TBool state) SMTG_OVERRIDE
    {
        if (state) { engine.setSampleRate (processSetup.sampleRate); applyParams (); engine.reset (); }
        return kResultOk;
    }
    tresult PLUGIN_API setProcessing (TBool) SMTG_OVERRIDE { return kResultOk; }

    static int presetIndex (double n) { return std::min (kNumPresets - 1, std::max (0, (int)std::lround (n * (kNumPresets - 1)))); }

    // Put the knob positions of a preset into val[]; Volume stays as it is.
    void takePreset (int index)
    {
        loaded = index;
        for (int i = 0; i < kNumParams; i++) if (i != pVolume) val[i] = defaultOf (i);
        for (const Change* c = kPresets[index].c; c->id >= 0; c++) val[c->id] = toNorm (c->id, c->v);
    }

    // Hand changed knob positions to the engine.
    void applyParams ()
    {
        for (int i = 0; i < kNumParams; i++) { const double n = val[i]; if (n != used[i]) { used[i] = n; engine.p[i] = diep::toPlain (i, n); } }
    }

    // The audio callback: called by the host for every block of samples.
    tresult PLUGIN_API process (ProcessData& data) SMTG_OVERRIDE
    {
        // 1. Knob movements since the last block (the last point of each queue is used). Preset goes
        //    first: other knobs in the same block then win over the preset.
        if (IParameterChanges* pc = data.inputParameterChanges) {
            const int32 n = pc->getParameterCount ();
            for (int pass = 0; pass < 2; pass++)
                for (int32 i = 0; i < n; i++) {
                    IParamValueQueue* q = pc->getParameterData (i);
                    if (!q) continue;
                    const ParamID id = q->getParameterId (); const int slot = id < (ParamID)kNumAll ? (int)id : -1; const int32 pts = q->getPointCount ();
                    if (slot < 0 || (id == kPreset) != (pass == 0)) continue;
                    int32 off; ParamValue v;
                    if (pts < 1 || q->getPoint (pts - 1, off, v) != kResultTrue) continue;
                    val[slot] = v;
                    if (id == kPreset && presetIndex (v) != audioPreset) {
                        audioPreset = presetIndex (v);
                        if (loaded != audioPreset) takePreset (audioPreset);   // unless setParamNormalized below was first
                        announce = true;
                    }
                }
        }
        // 2. Tell the host about the values a preset changed.
        if (announce.exchange (false) && data.outputParameterChanges)
            for (int i = 0; i < kNumParams; i++) { int32 qi, pi; if (IParamValueQueue* q = data.outputParameterChanges->addParameterData ((ParamID)i, qi)) q->addPoint (0, val[i], pi); }
        applyParams ();
        // 3. MIDI notes. A note-on with velocity 0 counts as a note-off.
        if (IEventList* ev = data.inputEvents) {
            const int32 n = ev->getEventCount ();
            for (int32 i = 0; i < n; i++) {
                Event e;
                if (ev->getEvent (i, e) != kResultOk) continue;
                if (e.type == Event::kNoteOnEvent && e.noteOn.velocity > 0.f) engine.noteOn (e.noteOn.pitch, e.noteOn.velocity, e.sampleOffset);
                else if (e.type == Event::kNoteOnEvent) engine.noteOff (e.noteOn.pitch, e.sampleOffset);
                else if (e.type == Event::kNoteOffEvent) engine.noteOff (e.noteOff.pitch, e.sampleOffset);
            }
        }
        if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 1 || !data.outputs[0].channelBuffers32)
            return kResultOk;
        // 4. Render: mono, the same on both channels.
        float* l = data.outputs[0].channelBuffers32[0];
        float* r = data.outputs[0].numChannels > 1 ? data.outputs[0].channelBuffers32[1] : nullptr;
#if defined(__SSE2__)
        // Numbers too small to hear count as zero, or they would slow the processor down.
        const unsigned int csr = _mm_getcsr (); _mm_setcsr (csr | 0x8040);
#endif
        engine.process (l, data.numSamples);
#if defined(__SSE2__)
        _mm_setcsr (csr);
#endif
        if (r) memcpy (r, l, data.numSamples * sizeof (float));
        data.outputs[0].silenceFlags = 0;
        return kResultOk;
    }

    // ---- state: version, number of values, then every normalized value. If the parameters
    // ever change, raise kStateVersion.
    tresult PLUGIN_API setState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian);
        uint32 version = 0, count = 0;
        if (!s.readInt32u (version) || !s.readInt32u (count)) return kResultFalse;
        if (version != kStateVersion || count != (uint32)kNumAll) return kResultOk;   // another layout: keep defaults
        double v[kNumAll];
        for (double& x : v) { if (!s.readDouble (x)) return kResultFalse; x = x == x ? std::min (1.0, std::max (0.0, x)) : 0.0; }
        loaded = audioPreset = controlPreset = presetIndex (v[kPreset]);   // restoring is not choosing a preset
        for (int i = 0; i < kNumAll; i++) setParamNormalized ((ParamID)i, v[i]);
        return kResultOk;
    }
    tresult PLUGIN_API getState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian);
        s.writeInt32u (kStateVersion);
        s.writeInt32u (kNumAll);
        for (int i = 0; i < kNumAll; i++) s.writeDouble (val[i]);
        return kResultOk;
    }

    // The host sets a value through the controller interface (its knobs, not the audio thread).
    tresult PLUGIN_API setParamNormalized (ParamID tag, ParamValue value) SMTG_OVERRIDE
    {
        const int slot = tag < (ParamID)kNumAll ? (int)tag : -1;
        if (slot >= 0) val[slot] = value;
        const tresult res = SingleComponentEffect::setParamNormalized (tag, value);
        if (tag == kPreset && presetIndex (value) != controlPreset) {
            controlPreset = presetIndex (value);
            if (loaded != controlPreset) takePreset (controlPreset);          // unless process() was first
            for (int i = 0; i < kNumParams; i++) SingleComponentEffect::setParamNormalized (i, val[i]);
            if (componentHandler) componentHandler->restartComponent (kParamValuesChanged);
        }
        return res;
    }

private:
    Engine engine;
    double val[kNumAll];                   // current normalized value of every parameter
    double used[kNumParams] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};   // what the engine already has
    // A host may report a preset change on the audio side, on the controller side, or on both. Each side
    // remembers what it last saw; "loaded" is the preset whose values were last put into val[].
    std::atomic<int> audioPreset {0}, controlPreset {0}, loaded {0};
    std::atomic<bool> announce {false};
};

// The plug-in factory: what the host reads when it scans the file.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kDiepUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Diep - 808 Bass", 0,
                PlugType::kInstrumentSynth, DIEP_VERSION, kVstVersionString, Diep::createInstance)
END_FACTORY
