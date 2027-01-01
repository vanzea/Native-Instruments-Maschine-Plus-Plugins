// Huiver - feedback drone synthesizer, VST3 instrument (headless: no editor window).
//
// WHAT THIS FILE IS
// huiver_engine.h makes the sound (a port of the open-source Audrey II, see the credits there) and
// knows nothing about VST. This file wraps it as a VST3 plug-in: it declares the parameters the host
// shows as knobs, receives their values, forwards MIDI notes and the transport state to the engine,
// and saves and restores the settings with the project. It uses SingleComponentEffect, the SDK class
// that puts the audio processor and the parameter controller into one object.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "base/source/fstreamer.h"
#include "huiver_engine.h"
#include <cstdio>

using namespace Steinberg;
using namespace Steinberg::Vst;

#define HUIVER_VERSION "1.1.0"
static const FUID kHuiverUID (0x5B0E93A7, 0xD4614C2F, 0xA37819E6, 0x0CF25D84);

// Parameter ids, in the order the host shows them (Maschine: eight per page). An id must never
// change meaning between versions; if the layout ever changes, raise kStateVersion.
enum ParamId : ParamID {
    pPitch = 0, pFeedback, pBody, pLowPass, pHighPass, pRevMix, pRevDecay, pVolume,      // page 1: the loop
    pEchoSend, pEchoTime, pEchoFb, pEchoHalf, pNotes, pGlide, pStrike, pRelease,         // page 2: echo and notes
    pDrift, pDriftSpeed, pRun,                                                           // page 3: by itself
    kNumParams
};
static const uint32 kStateVersion = 1;
// Which of the engine's original knobs a parameter is, or -1.
static int knobOf (int id)
{
    static const int map[11] = {huiver::kPitch, huiver::kFeedback, huiver::kBody, huiver::kLowPass, huiver::kHighPass, huiver::kRevMix, huiver::kRevDecay, huiver::kVolume,
                                huiver::kEchoSend, huiver::kEchoTime, huiver::kEchoFb};
    return id < 11 ? map[id] : -1;
}
static float glideSec (double n) { return (float)(0.01 * std::pow (500.0, n)); }      // 10 ms .. 5 s
static float releaseSec (double n) { return (float)(0.05 * std::pow (200.0, n)); }    // 50 ms .. 10 s
static double defaultOf (int id)
{
    static const huiver::Engine e {};      // the engine's own starting values
    if (knobOf (id) >= 0) return e.knob[knobOf (id)];
    switch (id) {
        case pNotes: return 0.5;                                       // Pitch
        case pGlide: return std::log (20.0) / std::log (500.0);        // 0.2 s, as in the original
        case pStrike: return 0.3;
        case pRelease: return std::log (20.0) / std::log (200.0);      // 1 s
        case pDrift: return 0.2;
        case pDriftSpeed: return 0.4;
        default: return 0.0;
    }
}

// A knob from 0 to 1 that shows the value it stands for: a note, decibels, hertz, seconds or percent.
class Knob : public Parameter
{
public:
    Knob (const char* title, ParamID id)
    {
        UString (info.title, 128).fromAscii (title);
        info.id = id; info.flags = ParameterInfo::kCanAutomate; info.stepCount = 0; info.defaultNormalizedValue = valueNormalized = defaultOf (id);
    }
    void toString (ParamValue n, String128 out) const SMTG_OVERRIDE
    {
        static const char* names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        char s[40]; const float v = knobOf (info.id) >= 0 ? huiver::knobValue (knobOf (info.id), (float)n) : 0;
        switch (info.id) {
            case pPitch: { const int k = (int)std::lround (v); snprintf (s, sizeof (s), "%s%d %.1fHz", names[k % 12], k / 12 - 1, huiver::noteToHz (v)); break; }
            case pFeedback: snprintf (s, sizeof (s), "%+.1f dB", v); break;
            case pBody: snprintf (s, sizeof (s), "%.1f ms", v * 1000); break;
            case pLowPass: case pHighPass: snprintf (s, sizeof (s), "%.0f Hz", v); break;
            case pEchoTime: snprintf (s, sizeof (s), "%.2f s", v); break;
            case pEchoFb: snprintf (s, sizeof (s), "%.0f %%", v * 100); break;
            case pGlide: snprintf (s, sizeof (s), "%.2f s", glideSec (n)); break;
            case pRelease: snprintf (s, sizeof (s), "%.2f s", releaseSec (n)); break;
            default: snprintf (s, sizeof (s), "%.0f %%", n * 100);
        }
        UString (out, 128).fromAscii (s);
    }
};

class Huiver : public SingleComponentEffect, public IMidiMapping
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Huiver); }

    Huiver ()
    {
        for (int i = 0; i < kNumParams; i++) val[i] = defaultOf (i);
        processContextRequirements.needTransportState ();
    }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        addEventInput (STR16 ("Event In"), 1);
        static const char* names[kNumParams] = {"Pitch", "Feedback", "Body", "LowPass", "HighPass", "RevMix", "RevDecay", "Volume",
                                                "EchoSend", "EchoTime", "EchoFdbk", "EchoHalf", "Notes", "Glide", "Strike", "Release",
                                                "Drift", "DriftSpd", "Run"};
        auto list = [&] (int id, std::initializer_list<const TChar*> items) {
            String128 t; UString (t, 128).fromAscii (names[id]);
            auto* p = new StringListParameter (t, id, nullptr, ParameterInfo::kCanAutomate | ParameterInfo::kIsList);
            for (const TChar* s : items) p->appendString (s);
            p->getInfo ().defaultNormalizedValue = defaultOf (id); p->setNormalized (defaultOf (id));
            parameters.addParameter (p);
        };
        for (int i = 0; i < kNumParams; i++) {
            if (i == pEchoHalf) list (i, {STR16 ("Off"), STR16 ("On")});
            else if (i == pNotes) list (i, {STR16 ("Off"), STR16 ("Pitch"), STR16 ("Gate")});
            else if (i == pRun) list (i, {STR16 ("Always"), STR16 ("Transport")});
            else parameters.addParameter (new Knob (names[i], i));
        }
        return kResultOk;
    }

    // MIDI controllers move the knobs: page 1 is CC 12 to 19, and so on. The whole list is in midi_cc.h.
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE { return midicc::find (parameters, bus, cc, id); }
    OBJ_METHODS (Huiver, SingleComponentEffect)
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
    // A drone has no end of its own.
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return kInfiniteTail; }
    tresult PLUGIN_API setupProcessing (ProcessSetup& setup) SMTG_OVERRIDE
    {
        engine.setSampleRate ((float)setup.sampleRate);
        return SingleComponentEffect::setupProcessing (setup);
    }
    tresult PLUGIN_API setActive (TBool state) SMTG_OVERRIDE
    {
        if (state) { engine.setSampleRate ((float)processSetup.sampleRate); applyParams (); engine.reset (); }
        return kResultOk;
    }
    tresult PLUGIN_API setProcessing (TBool) SMTG_OVERRIDE { return kResultOk; }

    // Hand the parameter values to the engine.
    void applyParams ()
    {
        for (int i = 0; i < kNumParams; i++) if (knobOf (i) >= 0) engine.knob[knobOf (i)] = (float)val[i];
        engine.echoHalf = val[pEchoHalf] > 0.5;
        engine.noteMode = std::min (2, std::max (0, (int)std::lround (val[pNotes] * 2.0)));
        engine.glide = glideSec (val[pGlide]); engine.strike = (float)val[pStrike]; engine.release = releaseSec (val[pRelease]);
        engine.drift = (float)val[pDrift]; engine.driftSpeed = (float)val[pDriftSpeed];
        engine.onlyWhilePlaying = val[pRun] > 0.5;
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
        const bool playing = data.processContext && (data.processContext->state & ProcessContext::kPlaying);
        // 3. Render, in chunks so that any host block size works.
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
        if (version != kStateVersion) return kResultOk;   // another layout: keep defaults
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
    huiver::Engine engine;
    double val[kNumParams];          // current normalized value of every parameter
    float bufL[kChunk], bufR[kChunk];
};

// The plug-in factory: what the host reads when it scans the file.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kHuiverUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Huiver - Drone", 0,
                PlugType::kInstrumentSynth, HUIVER_VERSION, kVstVersionString, Huiver::createInstance)
END_FACTORY
