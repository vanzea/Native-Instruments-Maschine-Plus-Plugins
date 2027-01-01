// Veldwerk - synthetic stereo field recordings, VST3 instrument (headless: no editor window).
//
// WHAT THIS FILE IS
// veldwerk_engine.h makes the sound and knows nothing about VST. This file wraps it as a VST3
// plug-in: it declares the parameters the host shows as knobs, receives their values, forwards MIDI
// notes (pads 36-43 trigger single events), reads whether the host's transport is playing, and saves
// and restores the settings with the project. It uses SingleComponentEffect, the SDK class that puts
// the audio processor and the parameter controller into one object.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ustring.h"
#include <cstdio>
#include "veldwerk_engine.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

#define VELDWERK_VERSION "2.1.0"
static const FUID kVeldwerkUID (0x4F1C8A62, 0xD3B54E07, 0x9A6E21F8, 0x37C0B95D);

// Parameter ids, in the order the host shows them (Maschine: eight per page). An id must never
// change meaning between versions; if the layout ever changes, raise kStateVersion.
enum ParamId : ParamID {
    kScene = 0, kWind, kRain, kWater, kLife, kHuman, kSpace, kWidth,   // page 1: what is in the air
    kMic, kDistance, kDrift, kHiss, kTone, kGain, kSeed, kRun,
    kBusy,                                                             // added in 1.1
    kNumParams
};
// Defaults, normalized to 0..1 as VST3 requires. Wind .. Reverb at 50 % = the scene's own amounts.
// Mic runs 5..60 cm: (17 - 5) / 55 = 17 cm. Seed position 0 = seed 1.
static const double kDefaults[kNumParams] = {
    0.0, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5,
    0.46468, 0.5, 0.3, 0.35, 0.5, 0.55, 0.0, 0.0,   // Mic 0.46468 = 17 cm on the 2 cm .. 2 m scale
    0.5};
// The host shows the knobs in the order initialize() adds them, eight per page:
//   page 1  Scene, Busy, Wind, Rain, Water, Wildlife, Human, Reverb
//   page 2  Width, Mic, Distance, Drift, Hiss, Tone, Gain, Seed
//   page 3  Run
// The ids above never change meaning, so projects saved with 1.0 still load (Busy then starts at 50 %).
static const uint32 kStateVersion = 2;   // 2 (1.3): new scales for Mic and Distance; version 1 states are converted

// Mic and Distance run on logarithmic scales, so equal turns feel even.
static inline double micCm (double v) { return 2.0 * std::pow (100.0, v); }            // 2 cm .. 2 m, 17 cm at 0.46468
static inline double distFactor (double v) { return std::pow (10.0, (v - 0.5) * 2.0); } // 1/10 .. 10 times, 1 at 0.5

// A knob whose value text is computed: Mic in centimetres, Distance as a factor.
class ShapedParameter : public Parameter
{
public:
    enum Mode { kMicCm = 0, kDistFactor };
    ShapedParameter (const TChar* title, ParamID id, const TChar* units, double def, Mode m) : mode (m)
    {
        info.id = id; UString (info.title, str16BufferSize (String128)).assign (title);
        UString (info.units, str16BufferSize (String128)).assign (units);
        info.flags = ParameterInfo::kCanAutomate; info.stepCount = 0; info.defaultNormalizedValue = def;
        setNormalized (def);
    }
    void toString (ParamValue v, String128 out) const SMTG_OVERRIDE
    {
        char buf[32];
        if (mode == kMicCm) { const double cm = micCm (v); snprintf (buf, sizeof (buf), cm < 10 ? "%.1f" : "%.0f", cm); }
        else { const double f = distFactor (v); snprintf (buf, sizeof (buf), f < 1 ? "%.2fx" : "%.1fx", f); }
        UString (out, str16BufferSize (String128)).fromAscii (buf);
    }
    bool fromString (const TChar* text, ParamValue& v) const SMTG_OVERRIDE
    {
        UString128 s; s.assign (text); double x = 0;
        if (!s.scanFloat (x) || x <= 0) return false;
        v = mode == kMicCm ? std::log (x / 2.0) / std::log (100.0) : 0.5 + std::log10 (x) / 2.0;
        v = std::min (1.0, std::max (0.0, v));
        return true;
    }
private:
    Mode mode;
};

class Veldwerk : public SingleComponentEffect, public IMidiMapping
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Veldwerk); }

    Veldwerk () { for (int i = 0; i < kNumParams; i++) val[i] = kDefaults[i]; }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        // One stereo output and one MIDI input; no audio input (it is an instrument).
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        addEventInput (STR16 ("Event In"), 1);
        processContextRequirements.needTransportState ();

        const int32 f = ParameterInfo::kCanAutomate;
        // Helper for the knobs that simply run from 0 to 100 %.
        auto plain = [&] (const TChar* title, ParamID id) {
            auto* p = new RangeParameter (title, id, STR16 ("%"), 0, 100, kDefaults[id] * 100.0, 0, f);
            p->setPrecision (0);
            parameters.addParameter (p);
        };
        auto* scene = new StringListParameter (STR16 ("Scene"), kScene, nullptr, f | ParameterInfo::kIsList);
        for (int k = 0; k < veldwerk::kScenes; k++) {
            TChar w[16]; int c = 0; for (const char* t = veldwerk::kScene[k].name; *t && c < 15; t++) w[c++] = (TChar)*t; w[c] = 0;
            scene->appendString (w);
        }
        parameters.addParameter (scene);
        plain (STR16 ("Busy"), kBusy);   // how often events happen, 50 % = as designed
        plain (STR16 ("Wind"), kWind);
        plain (STR16 ("Rain"), kRain);
        plain (STR16 ("Water"), kWater);
        plain (STR16 ("Wildlife"), kLife);
        plain (STR16 ("Human"), kHuman);
        plain (STR16 ("Reverb"), kSpace);
        plain (STR16 ("Width"), kWidth);   // first knob of page 2
        {   // microphone spacing in centimetres
            parameters.addParameter (new ShapedParameter (STR16 ("Mic"), kMic, STR16 ("cm"), kDefaults[kMic], ShapedParameter::kMicCm));
        }
        parameters.addParameter (new ShapedParameter (STR16 ("Distance"), kDistance, STR16 (""), 0.5, ShapedParameter::kDistFactor));
        plain (STR16 ("Drift"), kDrift);
        plain (STR16 ("Hiss"), kHiss);
        plain (STR16 ("Tone"), kTone);
        plain (STR16 ("Gain"), kGain);
        parameters.addParameter (new RangeParameter (STR16 ("Seed"), kSeed, nullptr, 1, 128, 1, 127, f));
        auto* run = new StringListParameter (STR16 ("Run"), kRun, nullptr, f | ParameterInfo::kIsList);
        run->appendString (STR16 ("Always"));
        run->appendString (STR16 ("Transport"));
        parameters.addParameter (run);
        // make the host-visible defaults and current values match the engine's
        for (int32 i = 0; i < kNumParams; i++)
            if (Parameter* p = parameters.getParameter (i)) { p->getInfo ().defaultNormalizedValue = kDefaults[i]; p->setNormalized (kDefaults[i]); }
        return kResultOk;
    }

    // MIDI controllers move the knobs: page 1 is CC 12 to 19, and so on. The whole list is in midi_cc.h.
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE { return midicc::find (parameters, bus, cc, id); }
    OBJ_METHODS (Veldwerk, SingleComponentEffect)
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
    // Ambience has no end; report a long tail so hosts keep calling process().
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return (uint32) (20.0 * (processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000.0)); }

    // The host announces the sample rate before playback starts.
    tresult PLUGIN_API setupProcessing (ProcessSetup& setup) SMTG_OVERRIDE
    {
        engine.setSampleRate (setup.sampleRate);
        return SingleComponentEffect::setupProcessing (setup);
    }
    tresult PLUGIN_API setActive (TBool state) SMTG_OVERRIDE
    {
        if (state) { engine.setSampleRate (processSetup.sampleRate); engine.reset (); }
        return kResultOk;
    }
    tresult PLUGIN_API setProcessing (TBool) SMTG_OVERRIDE { return kResultOk; }

    // Copy the normalized parameter values (0..1) into the engine's Params.
    void applyParams ()
    {
        veldwerk::Params& p = engine.p;
        p.scene = std::min (veldwerk::kScenes - 1, std::max (0, (int)std::lround (val[kScene] * (veldwerk::kScenes - 1))));
        p.wind = (float)val[kWind]; p.rain = (float)val[kRain]; p.water = (float)val[kWater];
        p.life = (float)val[kLife]; p.human = (float)val[kHuman]; p.space = (float)val[kSpace]; p.width = (float)val[kWidth];
        p.mic = (float)(micCm (val[kMic]) / 100.0);
        p.distance = (float)val[kDistance]; p.drift = (float)val[kDrift]; p.hiss = (float)val[kHiss];
        p.tone = (float)val[kTone]; p.gain = (float)val[kGain];
        p.seed = 1 + (int)std::lround (val[kSeed] * 127.0);
        p.transport = val[kRun] > 0.5;
        p.busy = (float)val[kBusy];
    }

    // The audio callback: called by the host for every block of samples.
    tresult PLUGIN_API process (ProcessData& data) SMTG_OVERRIDE
    {
        // 1. Knob movements since the last block (only the last point of each queue is used).
        if (IParameterChanges* pc = data.inputParameterChanges) {
            int32 n = pc->getParameterCount ();
            for (int32 i = 0; i < n; i++) {
                IParamValueQueue* q = pc->getParameterData (i);
                if (!q) continue;
                ParamID id = q->getParameterId ();
                int32 pts = q->getPointCount ();
                int32 off; ParamValue v;
                if (id < kNumParams && pts > 0 && q->getPoint (pts - 1, off, v) == kResultTrue) val[id] = v;
            }
        }
        applyParams ();
        // 2. MIDI: note-ons and note-offs go to the engine with their position inside the block.
        //    A note-on with velocity 0 is, by MIDI convention, a note-off.
        if (IEventList* ev = data.inputEvents) {
            int32 n = ev->getEventCount ();
            for (int32 i = 0; i < n; i++) {
                Event e;
                if (ev->getEvent (i, e) != kResultOk) continue;
                const int off = std::max<int32> (0, e.sampleOffset);
                if (e.type == Event::kNoteOnEvent && e.noteOn.velocity > 0.f) engine.noteOn (e.noteOn.pitch, e.noteOn.velocity, off);   // pads 36-43 trigger events
            }
        }
        if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 1 || !data.outputs[0].channelBuffers32)
            return kResultOk;
        // 3. Transport: only needed when Run = Transport.
        bool playing = false;
        if (ProcessContext* c = data.processContext) playing = (c->state & ProcessContext::kPlaying) != 0;
        // 4. Render, in chunks so that any host block size works.
        float* l = data.outputs[0].channelBuffers32[0];
        float* r = data.outputs[0].numChannels > 1 ? data.outputs[0].channelBuffers32[1] : nullptr;
        int32 done = 0;
        while (done < data.numSamples) {
            int32 n = std::min<int32> (kChunk, data.numSamples - done);
            engine.process (bufL, bufR, n, playing);
            memcpy (l + done, bufL, n * sizeof (float));
            if (r) memcpy (r + done, bufR, n * sizeof (float));
            done += n;
        }
        data.outputs[0].silenceFlags = 0;
        return kResultOk;
    }

    // ---- state: version, number of values, then every normalized value
    tresult PLUGIN_API setState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian);
        uint32 version = 0, count = 0;
        if (!s.readInt32u (version) || !s.readInt32u (count)) return kResultFalse;
        if (version != kStateVersion && version != 1) return kResultOk;   // an unknown layout: keep defaults
        for (uint32 i = 0; i < count; i++) {
            double v;
            if (!s.readDouble (v)) break;
            if (i < kNumParams) val[i] = std::min (1.0, std::max (0.0, v));
        }
        if (version == 1) {   // saved by 1.0 .. 1.2: convert Mic (5 .. 60 cm, linear) and Distance (1/4 .. 4 times) to the new scales
            const double cm = 5.0 + 55.0 * val[kMic], f = std::pow (2.0, (val[kDistance] - 0.5) * 4.0);
            val[kMic] = std::min (1.0, std::max (0.0, std::log (cm / 2.0) / std::log (100.0)));
            val[kDistance] = std::min (1.0, std::max (0.0, 0.5 + std::log10 (f) / 2.0));
        }
        for (int i = 0; i < kNumParams; i++) setParamNormalized (i, val[i]);
        applyParams ();
        return kResultOk;
    }
    tresult PLUGIN_API getState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian);
        s.writeInt32u (kStateVersion);
        s.writeInt32u (kNumParams);
        for (int i = 0; i < kNumParams; i++) s.writeDouble (val[i]);
        return kResultOk;
    }
    // keep the audio side in step when the host sets a value through the controller interface
    tresult PLUGIN_API setParamNormalized (ParamID tag, ParamValue value) SMTG_OVERRIDE
    {
        if (tag < kNumParams) val[tag] = value;
        return SingleComponentEffect::setParamNormalized (tag, value);
    }

private:
    static const int32 kChunk = 512;
    veldwerk::Engine engine;
    double val[kNumParams];          // current normalized value of every parameter
    float bufL[kChunk], bufR[kChunk];
};

// The plug-in factory: what the host reads when it scans the file. Vendor name, then the class:
// its unique id, category, name, sub-category ("Instrument|Synth"), version and constructor.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kVeldwerkUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Veldwerk - Ambience", 0,
                PlugType::kInstrument, VELDWERK_VERSION, kVstVersionString, Veldwerk::createInstance)
END_FACTORY
