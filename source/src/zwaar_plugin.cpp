// Zwaar - monophonic overdriven bass synthesizer, VST3 instrument (headless: no editor window).
//
// WHAT THIS FILE IS
// zwaar_engine.h makes the sound and knows nothing about VST. This file wraps it as a VST3 plug-in:
// it declares the parameters the host shows as knobs, receives their values, forwards MIDI notes
// to the engine with sample-accurate timing, and saves and restores the settings with the project.
// It uses SingleComponentEffect, the SDK class that puts the audio processor and the parameter
// controller into one object.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "base/source/fstreamer.h"
#include "zwaar_engine.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

#define ZWAAR_VERSION "1.4.0"
static const FUID kZwaarUID (0x9D27E4B1, 0x5A3C4E86, 0xB1F09C62, 0x7E4A30D8);

// Parameter ids, in the order the host shows them (Maschine: eight per page). An id must never
// change meaning between versions; if the layout ever changes, raise kStateVersion.
enum ParamId : ParamID {
    kWeight = 0, kDirt, kGrowl, kBite, kDetune, kMotion, kGlide, kVolume,   // page 1: the sound
    kAttack, kRelease, kDecay, kReso, kTone, kWidth, kCrush, kOctave,       // page 2: shaping
    kUpper, kNoise, kSpace, kLowPass, kSubOct,                                 // page 3: added in 1.1 and 1.2 (ids 0..15 are unchanged)
    kNumParams
};
// Defaults, normalized to 0..1 as VST3 requires. Octave has four positions (-2, -1, 0, +1): 2/3 = "0".
static const double kDefaults[kNumParams] = {
    0.8, 0.6, 0.45, 0.5, 0.45, 0.35, 0.35, 0.7,
    0.3, 0.45, 0.45, 0.35, 0.5, 0.3, 0.0, 2.0 / 3.0,
    0.5, 0.15, 0.2, 1.0, 0.0};
static const uint32 kStateVersion = 1;

class Zwaar : public SingleComponentEffect, public IMidiMapping
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Zwaar); }

    Zwaar () { for (int i = 0; i < kNumParams; i++) val[i] = kDefaults[i]; }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        // One stereo output and one MIDI input; no audio input (it is an instrument).
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        addEventInput (STR16 ("Event In"), 1);

        const int32 f = ParameterInfo::kCanAutomate;
        // Helper for the knobs that simply run from 0 to 100 %.
        auto plain = [&] (const TChar* title, ParamID id) {
            auto* p = new RangeParameter (title, id, STR16 ("%"), 0, 100, kDefaults[id] * 100.0, 0, f);
            p->setPrecision (0);
            parameters.addParameter (p);
        };
        static const TChar* names[kOctave] = {
            STR16 ("Weight"), STR16 ("Dirt"), STR16 ("Growl"), STR16 ("Bite"), STR16 ("Detune"), STR16 ("Motion"), STR16 ("Glide"), STR16 ("Volume"),
            STR16 ("Attack"), STR16 ("Release"), STR16 ("Decay"), STR16 ("Reso"), STR16 ("Tone"), STR16 ("Width"), STR16 ("Crush")};
        for (int32 i = 0; i < kOctave; i++) plain (names[i], i);
        auto* oct = new StringListParameter (STR16 ("Octave"), kOctave, nullptr, f | ParameterInfo::kIsList);
        oct->appendString (STR16 ("-2"));
        oct->appendString (STR16 ("-1"));
        oct->appendString (STR16 ("0"));
        oct->appendString (STR16 ("+1"));
        parameters.addParameter (oct);
        plain (STR16 ("Upper"), kUpper);
        plain (STR16 ("Noise"), kNoise);
        plain (STR16 ("Space"), kSpace);
        plain (STR16 ("LowPass"), kLowPass);   // 100 % = open
        plain (STR16 ("SubOct"), kSubOct);     // sine one octave below the note, 0 = off
        // make the host-visible defaults and current values match the engine's
        for (int32 i = 0; i < kNumParams; i++)
            if (Parameter* p = parameters.getParameter (i)) { p->getInfo ().defaultNormalizedValue = kDefaults[i]; p->setNormalized (kDefaults[i]); }
        return kResultOk;
    }

    // MIDI controllers move the knobs: page 1 is CC 12 to 19, and so on. The whole list is in midi_cc.h.
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE { return midicc::find (parameters, bus, cc, id); }
    OBJ_METHODS (Zwaar, SingleComponentEffect)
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
    // A note may ring on for up to its release time (2 s at most) after the key is let go.
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return (uint32) (2.0 * (processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000.0)); }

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
        zwaar::Params& p = engine.p;
        p.weight = (float)val[kWeight]; p.dirt = (float)val[kDirt]; p.growl = (float)val[kGrowl]; p.bite = (float)val[kBite];
        p.detune = (float)val[kDetune]; p.motion = (float)val[kMotion]; p.glide = (float)val[kGlide]; p.volume = (float)val[kVolume];
        p.attack = (float)val[kAttack]; p.release = (float)val[kRelease]; p.decay = (float)val[kDecay]; p.reso = (float)val[kReso];
        p.tone = (float)val[kTone]; p.width = (float)val[kWidth]; p.crush = (float)val[kCrush];
        p.upper = (float)val[kUpper]; p.noise = (float)val[kNoise]; p.space = (float)val[kSpace]; p.lowpass = (float)val[kLowPass]; p.subOct = (float)val[kSubOct];
        p.octave = std::min (1, std::max (-2, (int)std::lround (val[kOctave] * 3.0) - 2));   // list position 0..3 -> -2..+1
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
                if (e.type == Event::kNoteOnEvent) { if (e.noteOn.velocity > 0.f) engine.noteOn (e.noteOn.pitch, e.noteOn.velocity, off); else engine.noteOff (e.noteOn.pitch, off); }
                else if (e.type == Event::kNoteOffEvent) engine.noteOff (e.noteOff.pitch, off);
            }
        }
        if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 1 || !data.outputs[0].channelBuffers32)
            return kResultOk;
        // 3. Render, in chunks so that any host block size works.
        float* l = data.outputs[0].channelBuffers32[0];
        float* r = data.outputs[0].numChannels > 1 ? data.outputs[0].channelBuffers32[1] : nullptr;
        int32 done = 0;
        while (done < data.numSamples) {
            int32 n = std::min<int32> (kChunk, data.numSamples - done);
            engine.process (bufL, bufR, n);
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
        if (version != kStateVersion) return kResultOk;   // saved with another parameter layout: keep defaults
        for (uint32 i = 0; i < count; i++) {
            double v;
            if (!s.readDouble (v)) break;
            if (i < kNumParams) { val[i] = std::min (1.0, std::max (0.0, v)); setParamNormalized (i, val[i]); }
        }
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
    zwaar::Engine engine;
    double val[kNumParams];          // current normalized value of every parameter
    float bufL[kChunk], bufR[kChunk];
};

// The plug-in factory: what the host reads when it scans the file. Vendor name, then the class:
// its unique id, category, name, sub-category ("Instrument|Synth"), version and constructor.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kZwaarUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Zwaar - Bass", 0,
                PlugType::kInstrumentSynth, ZWAAR_VERSION, kVstVersionString, Zwaar::createInstance)
END_FACTORY
