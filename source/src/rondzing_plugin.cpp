// Rondzing - physical-modelling feedback synthesizer, VST3 instrument (headless: no editor window).
//
// WHAT THIS FILE IS
// rondzing_engine.h makes the sound (a port of the browser page in source/ref/) and knows nothing
// about VST. This file wraps it as a VST3 plug-in: it declares the parameters the host shows as knobs,
// receives their values, forwards MIDI notes to the engine, and saves and restores the settings with
// the project. It uses SingleComponentEffect, the SDK class that puts the audio processor and the
// parameter controller into one object.
//
// THE PRESET KNOB
// Preset changes other parameters. The host has to hear about that, or its knobs would show old
// values. So a preset change is (1) applied to all values, (2) announced through the processor's
// outgoing parameter queue, and (3) announced with restartComponent. The sound is right even if a host
// ignores both. Loading a project never triggers it.
//
// WHEEL, BEND AND SUSTAIN
// VST3 has no MIDI controllers: a plug-in tells the host which parameter each controller moves
// (IMidiMapping). So the modulation wheel, pitch bend and sustain pedal are ordinary knobs here, and a
// host that supports the mapping lets a keyboard move them.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "rondzing_engine.h"
#include <atomic>
#include <cstdio>
#include <string>
#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace rondzing;

#define RONDZING_VERSION "1.1.0"
static const FUID kRondzingUID (0x2D7C5EB1, 0x8F034A96, 0xB1E260D8, 0x5A9C37F4);

// Parameter ids: 0..21 are the engine's (rondzing::Id), the rest is added here. An id must never
// change meaning between versions, or saved projects break.
enum Extra { kPreset = kNumParams, kKill, kRub, kGrip, kWheel, kBend, kSustain, kLinger, kNumAll };
static const uint32 kStateVersion = 1;

// The order in which the host shows them; Maschine makes pages of eight.
static const int kOrder[kNumAll] = {
    kPreset, mode, force, decay, tone, node, body, output,          // 1 exciter
    pitch, stiff, ring, drop, organic, filter, mono, track,         // 2 resonator and voices
    mix, tension, feedback, contact, grit, chamber, size, kKill,    // 3 tank, drive and space
    kRub, kGrip, kWheel, kBend, kSustain, kLinger,                  // 4 playing
};
struct ExtraDef { const char* label; double def; const char* items; };
static const ExtraDef kExtra[kNumAll - kNumParams] = {{"Preset", 0, "*"}, {"Kill", 0, "-|Kill"}, {"Rub", 0, ""}, {"Grip", .5, ""}, {"Wheel", 0, ""}, {"Bend", .5, ""}, {"Sustain", 0, "Off|On"}, {"Linger", 1, "Off|On"}};

// A new instance starts with the first preset, like the page.
static double defaultOf (int id) { return id < kNumParams ? toNorm (id, kPresets[0].v[id]) : kExtra[id - kNumParams].def; }
static void widen (const char* s, String128 out) { int k = 0; for (; s[k] && k < 127; k++) out[k] = (TChar)s[k]; out[k] = 0; }

// A knob with the page's range, curve and way of writing the value.
class Knob : public Parameter
{
public:
    explicit Knob (int id)
    {
        String128 t; widen (id < kNumParams ? kDefs[id].label : kExtra[id - kNumParams].label, t);
        UString (info.title, 128).assign (t);
        info.id = id; info.flags = ParameterInfo::kCanAutomate; info.stepCount = 0;
        info.defaultNormalizedValue = valueNormalized = defaultOf (id);
    }
    void toString (ParamValue n, String128 out) const SMTG_OVERRIDE
    {
        char s[32]; const int id = info.id;
        if (id == kBend) snprintf (s, sizeof (s), "%+.2f st", n * 4 - 2);
        else if (id >= kNumParams) snprintf (s, sizeof (s), "%.0f %%", n * 100);
        else {
            const double v = rondzing::toPlain (id, n);
            switch (kDefs[id].show) {
                case SECONDS: if (v < 1) snprintf (s, sizeof (s), "%.0f ms", v * 1000); else snprintf (s, sizeof (s), "%.2f s", v); break;
                case SEMI: snprintf (s, sizeof (s), "%.1f st", v); break;
                case DB: snprintf (s, sizeof (s), "%+.1f dB", v); break;
                case FILT: if (std::fabs (v) < .004) snprintf (s, sizeof (s), "Off"); else snprintf (s, sizeof (s), "%s %.0f", v < 0 ? "LP" : "HP", std::fabs (v) * 100); break;
                default: snprintf (s, sizeof (s), "%.0f %%", v * 100);
            }
        }
        widen (s, out);
    }
    // Typing a value is not supported (the Maschine+ has no way to do it).
    bool fromString (const TChar*, ParamValue&) const SMTG_OVERRIDE { return false; }
};

class Rondzing : public SingleComponentEffect, public IMidiMapping
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Rondzing); }

    Rondzing ()
    {
        for (int i = 0; i < kNumAll; i++) val[i] = defaultOf (i);
        for (double& u : used) u = -1;      // forces the first conversion
        processContextRequirements.needTransportState ();
    }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        addEventInput (STR16 ("Event In"), 1);
        for (int id : kOrder) {
            const bool own = id < kNumParams; std::string all = own ? kDefs[id].items : kExtra[id - kNumParams].items;
            if (all.empty ()) { parameters.addParameter (new Knob (id)); continue; }
            String128 t, item; widen (own ? kDefs[id].label : kExtra[id - kNumParams].label, t);
            auto* p = new StringListParameter (t, id, nullptr, ParameterInfo::kCanAutomate | ParameterInfo::kIsList);
            if (id == kPreset) for (const Preset& x : kPresets) { widen (x.name, item); p->appendString (item); }
            else for (size_t at = 0; at != std::string::npos;) {     // the choices are separated by |
                const size_t bar = all.find ('|', at); widen (all.substr (at, bar == std::string::npos ? bar : bar - at).c_str (), item); p->appendString (item); at = bar == std::string::npos ? bar : bar + 1;
            }
            p->getInfo ().defaultNormalizedValue = defaultOf (id); p->setNormalized (defaultOf (id));
            parameters.addParameter (p);
        }
        return kResultOk;
    }

    // Which parameter a MIDI controller moves.
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE
    {
        if (bus != 0) return kResultFalse;
        switch (cc) {
            case kCtrlModWheel: id = kWheel; return kResultTrue;
            case kPitchBend: id = kBend; return kResultTrue;
            case kCtrlSustainOnOff: id = kSustain; return kResultTrue;
            default: return midicc::find (parameters, bus, cc, id);      // the other knobs: see midi_cc.h
        }
    }
    OBJ_METHODS (Rondzing, SingleComponentEffect)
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
    // A lingering scrape or a tank with high feedback has no end of its own.
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return kInfiniteTail; }
    tresult PLUGIN_API setupProcessing (ProcessSetup& setup) SMTG_OVERRIDE
    {
        engine.setSampleRate (setup.sampleRate);
        return SingleComponentEffect::setupProcessing (setup);
    }
    tresult PLUGIN_API setActive (TBool state) SMTG_OVERRIDE
    {
        if (state) { engine.setSampleRate (processSetup.sampleRate); wasPlaying = false; for (double& u : used) u = -1; applyParams (); }
        return kResultOk;
    }
    tresult PLUGIN_API setProcessing (TBool) SMTG_OVERRIDE { return kResultOk; }

    static int presetIndex (double n) { return std::min (kNumPresets - 1, std::max (0, (int)std::lround (n * (kNumPresets - 1)))); }

    // Put the knob positions of a preset into val[]. Page 4's knobs and Kill are not part of a preset.
    void takePreset (int index)
    {
        loaded = index;
        for (int i = 0; i < kNumParams; i++) val[i] = toNorm (i, kPresets[index].v[i]);
    }

    // Hand changed knob positions to the engine.
    void applyParams ()
    {
        for (int i = 0; i < kNumAll; i++) {
            const double n = val[i]; if (n == used[i]) continue;
            const bool first = used[i] < 0; used[i] = n;
            if (i < kNumParams) { engine.p[i] = rondzing::toPlain (i, n); continue; }
            switch (i) {
                case kKill: if (!first && n > .5) engine.kill (); break;      // acts when it is turned to Kill
                case kRub: engine.rubSpeed = n; break;
                case kGrip: engine.rubGrip = n; break;
                case kWheel: engine.wheel = n; break;
                case kBend: engine.bend = n * 4 - 2; break;
                case kSustain: engine.setPedal (n > .5); break;
                case kLinger: engine.linger = n > .5; break;
                default: break;
            }
        }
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
        // 4. When Maschine stops, a scrape that would go on for ever dies away.
        const bool playing = data.processContext && (data.processContext->state & ProcessContext::kPlaying);
        if (wasPlaying && !playing) engine.stopLinger ();
        wasPlaying = playing;
        // 5. Render, in chunks so that any host block size works.
        float* l = data.outputs[0].channelBuffers32[0];
        float* r = data.outputs[0].numChannels > 1 ? data.outputs[0].channelBuffers32[1] : nullptr;
#if defined(__SSE2__)
        // Numbers too small to hear count as zero, or they would slow the processor down.
        const unsigned int csr = _mm_getcsr (); _mm_setcsr (csr | 0x8040);
#endif
        for (int32 done = 0; done < data.numSamples;) {
            const int32 n = std::min<int32> (kChunk, data.numSamples - done);
            engine.process (bufL, bufR, n);
            memcpy (l + done, bufL, n * sizeof (float));
            if (r) memcpy (r + done, bufR, n * sizeof (float));
            done += n;
        }
#if defined(__SSE2__)
        _mm_setcsr (csr);
#endif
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
        for (int i = 0; i < kNumAll; i++) s.writeDouble (i == kKill ? 0.0 : val[i]);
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
    static const int32 kChunk = 512;
    Engine engine;
    double val[kNumAll];                   // current normalized value of every parameter
    double used[kNumAll];                  // what the engine already has
    bool wasPlaying = false;
    // A host may report a preset change on the audio side, on the controller side, or on both. Each side
    // remembers what it last saw; "loaded" is the preset whose values were last put into val[].
    std::atomic<int> audioPreset {0}, controlPreset {0}, loaded {0};
    std::atomic<bool> announce {false};
    float bufL[kChunk], bufR[kChunk];
};

// The plug-in factory: what the host reads when it scans the file.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kRondzingUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Rondzing - Feedback", 0,
                PlugType::kInstrumentSynth, RONDZING_VERSION, kVstVersionString, Rondzing::createInstance)
END_FACTORY
