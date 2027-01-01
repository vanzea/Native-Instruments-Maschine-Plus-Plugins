// Lood - evolving heavy-bass drum generator, VST3 instrument (headless: no editor window).
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "base/source/fstreamer.h"
#include "lood_engine.h"

// WHAT THIS FILE IS
// The engine header knows nothing about VST. This file wraps it as a VST3 plug-in: it declares the
// parameters the host shows as knobs, receives their values, reads tempo and position from the
// host, forwards MIDI notes, and saves and restores the settings with the project.
// It uses SingleComponentEffect, the SDK class that puts the audio processor and the parameter
// controller into one object, which keeps a plug-in without its own window small.

using namespace Steinberg;
using namespace Steinberg::Vst;

#define LOOD_VERSION "2.2.0"
static const FUID kLoodUID (0x7E44B2C9, 0x1F6A4D03, 0xA85C3B17, 0x2D9E60F1);

// Parameter ids. Their order is the order in which the host shows them: Maschine puts eight on a
// page. An id must never change meaning between versions, or saved projects and automation break;
// when the layout does change, kStateVersion below is raised.
enum ParamId : ParamID {
    kDensity = 0, kComplexity, kEvolve, kChaos, kFill, kSwing, kBalance, kStyle,   // page 1: macros
    kDrive, kTone, kDecay, kSpace, kGlide, kRoot, kSineHz, kRun,                    // page 2: character
    kLevel0, kLevelLast = kLevel0 + lood::NV - 1,                                   // page 3: voice levels
    kVolume, kAccent, kSeed, kBass,                                                      // page 4
    kNumParams
};
static const double kSineMin = 25.0, kSineMax = 110.0, kSineDefault = 41.2;
// Default of every parameter, normalized to 0..1 as VST3 requires (the same order as the enum).
static const double kDefaults[kNumParams] = {
    0.5, 0.5, 0.35, 0.15, 0.4, 0.0, 0.7, 0.0,
    0.55, 0.35, 0.55, 0.35, 0.3, 2.0 / 11.0, (kSineDefault - kSineMin) / (kSineMax - kSineMin), 0.0,
    0.9, 0.6, 1.0, 0.5, 0.25, 0.35, 0.8, 0.3,
    0.7, 0.6, 0.0, 1.0};
// Written at the start of the saved state. A state saved with another layout is ignored.
static const uint32 kStateVersion = 2;

class Lood : public SingleComponentEffect, public IMidiMapping
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Lood); }

    Lood ()
    {
        for (int i = 0; i < kNumParams; i++) val[i] = kDefaults[i];
        // Tell the host which transport information process() needs.
        processContextRequirements.needTempo ().needProjectTimeMusic ().needTransportState ().needTimeSignature ();
    }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        // One stereo output and one MIDI input; no audio input (it is an instrument).
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        addEventInput (STR16 ("Event In"), 1);

        const int32 f = ParameterInfo::kCanAutomate;
        // Helper for the many knobs that simply run from 0 to 100 %.
        auto plain = [&] (const TChar* title, ParamID id) {   // shown as 0..100 %
            auto* p = new RangeParameter (title, id, STR16 ("%"), 0, 100, kDefaults[id] * 100.0, 0, f);
            p->setPrecision (0);
            parameters.addParameter (p);
        };
        plain (STR16 ("Density"), kDensity);
        plain (STR16 ("Complex"), kComplexity);
        plain (STR16 ("Evolve"), kEvolve);
        plain (STR16 ("Chaos"), kChaos);
        plain (STR16 ("Fill"), kFill);
        plain (STR16 ("Swing"), kSwing);
        plain (STR16 ("Balance"), kBalance);
        auto* style = new StringListParameter (STR16 ("Style"), kStyle, nullptr, f | ParameterInfo::kIsList);
        style->appendString (STR16 ("Half"));
        style->appendString (STR16 ("Broken"));
        style->appendString (STR16 ("Lurch"));
        style->appendString (STR16 ("Sparse"));
        parameters.addParameter (style);
        plain (STR16 ("Drive"), kDrive);
        plain (STR16 ("Tone"), kTone);
        plain (STR16 ("Decay"), kDecay);
        plain (STR16 ("Space"), kSpace);
        plain (STR16 ("Glide"), kGlide);
        auto* root = new StringListParameter (STR16 ("Root"), kRoot, nullptr, f | ParameterInfo::kIsList);
        static const TChar* notes[12] = {STR16 ("C"), STR16 ("C#"), STR16 ("D"), STR16 ("D#"), STR16 ("E"), STR16 ("F"),
                                         STR16 ("F#"), STR16 ("G"), STR16 ("G#"), STR16 ("A"), STR16 ("A#"), STR16 ("B")};
        for (int i = 0; i < 12; i++) root->appendString (notes[i]);
        parameters.addParameter (root);
        auto* hz = new RangeParameter (STR16 ("SineHz"), kSineHz, STR16 ("Hz"), kSineMin, kSineMax, kSineDefault, 0, f);
        hz->setPrecision (1);
        parameters.addParameter (hz);
        auto* run = new StringListParameter (STR16 ("Clock"), kRun, nullptr, f | ParameterInfo::kIsList);
        run->appendString (STR16 ("Host"));
        run->appendString (STR16 ("Free"));
        parameters.addParameter (run);
        static const TChar* names[lood::NV] = {STR16 ("Sine"), STR16 ("Snare"), STR16 ("Sub"), STR16 ("Growl"),
                                               STR16 ("Hat"), STR16 ("Clank"), STR16 ("Boom"), STR16 ("Swell")};
        for (int v = 0; v < lood::NV; v++) plain (names[v], kLevel0 + v);
        plain (STR16 ("Volume"), kVolume);
        plain (STR16 ("Accent"), kAccent);
        parameters.addParameter (new RangeParameter (STR16 ("Seed"), kSeed, nullptr, 1, 64, 1, 63, f));
        plain (STR16 ("Bass"), kBass);
        // make the host-visible defaults and current values match the engine's
        for (int32 i = 0; i < kNumParams; i++)
            if (Parameter* p = parameters.getParameter (i)) { p->getInfo ().defaultNormalizedValue = kDefaults[i]; p->setNormalized (kDefaults[i]); }
        return kResultOk;
    }

    // MIDI controllers move the knobs: page 1 is CC 12 to 19, and so on. The whole list is in midi_cc.h.
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE { return midicc::find (parameters, bus, cc, id); }
    OBJ_METHODS (Lood, SingleComponentEffect)
    DEFINE_INTERFACES
        DEF_INTERFACE (IMidiMapping)
    END_DEFINE_INTERFACES (SingleComponentEffect)
    REFCOUNT_METHODS (SingleComponentEffect)

    // Only "no input, one stereo output" is supported.
    tresult PLUGIN_API setBusArrangements (SpeakerArrangement*, int32 numIns, SpeakerArrangement* outputs, int32 numOuts) SMTG_OVERRIDE
    {
        if (numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kStereo) return kResultTrue;
        return kResultFalse;
    }
    // 32-bit float audio only.
    tresult PLUGIN_API canProcessSampleSize (int32 s) SMTG_OVERRIDE { return s == kSample32 ? kResultTrue : kResultFalse; }
    // Sound may ring on for up to a second after the transport stops.
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return (uint32) (processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000.0); }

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

    // Copy the normalized parameter values (0..1) into the engine's Macros, converting the
    // list-type parameters (Style, Seed, Clock, ...) to their real ranges.
    void applyParams ()
    {
        lood::Macros& m = engine.m;
        m.density = (float)val[kDensity]; m.complexity = (float)val[kComplexity]; m.evolve = (float)val[kEvolve];
        m.chaos = (float)val[kChaos]; m.fill = (float)val[kFill]; m.swing = (float)val[kSwing]; m.balance = (float)val[kBalance];
        m.style = std::min (lood::kNumStyles - 1, std::max (0, (int)std::lround (val[kStyle] * (lood::kNumStyles - 1))));
        m.drive = (float)val[kDrive]; m.tone = (float)val[kTone]; m.decay = (float)val[kDecay]; m.space = (float)val[kSpace];
        m.glide = (float)val[kGlide]; m.root = std::min (11, std::max (0, (int)std::lround (val[kRoot] * 11.0)));
        m.volume = (float)val[kVolume]; m.accent = (float)val[kAccent]; m.bass = (float)val[kBass];
        m.sineHz = (float)(kSineMin + val[kSineHz] * (kSineMax - kSineMin));
        m.seed = 1 + (int)std::lround (val[kSeed] * 63.0);
        m.freeRun = val[kRun] > 0.5;
        for (int v = 0; v < lood::NV; v++) m.level[v] = (float)val[kLevel0 + v];
    }

    // The audio callback: called by the host for every block of samples.
    tresult PLUGIN_API process (ProcessData& data) SMTG_OVERRIDE
    {
        // 1. Knob movements since the last block. Each parameter has a queue of points; only the last
        //    point is used, since the engine reads its macros once per block.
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
        // 2. MIDI notes: note-ons trigger the voices by hand.
        if (IEventList* ev = data.inputEvents) {
            int32 n = ev->getEventCount ();
            for (int32 i = 0; i < n; i++) {
                Event e;
                if (ev->getEvent (i, e) == kResultOk && e.type == Event::kNoteOnEvent && e.noteOn.velocity > 0.f)
                    engine.noteOn (e.noteOn.pitch, e.noteOn.velocity, std::max<int32> (0, e.sampleOffset));
            }
        }
        if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 1 || !data.outputs[0].channelBuffers32)
            return kResultOk;

        // 3. Transport: tempo, time signature, and (only while playing) the position in quarter notes.
        bool playing = false; double ppq = 0.0, tempo = 120.0; int num = 4, den = 4;
        if (ProcessContext* c = data.processContext) {
            if (c->state & ProcessContext::kTempoValid) tempo = c->tempo;
            if (c->state & ProcessContext::kTimeSigValid) { num = c->timeSigNumerator; den = c->timeSigDenominator; }
            if ((c->state & ProcessContext::kPlaying) && (c->state & ProcessContext::kProjectTimeMusicValid)) { playing = true; ppq = c->projectTimeMusic; }
        }
        float* l = data.outputs[0].channelBuffers32[0];
        float* r = data.outputs[0].numChannels > 1 ? data.outputs[0].channelBuffers32[1] : nullptr;
        int32 done = 0;
        const double ppqPerSample = tempo / (60.0 * (processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000.0));
        // 4. Render. ppq is advanced by hand for every chunk after the first.
        while (done < data.numSamples) {            // engine works in chunks so any host block size is fine
            int32 n = std::min<int32> (kChunk, data.numSamples - done);
            engine.process (bufL, bufR, n, playing, ppq + done * ppqPerSample, tempo, num, den);
            memcpy (l + done, bufL, n * sizeof (float));
            if (r) memcpy (r + done, bufR, n * sizeof (float));
            done += n;
        }
        // Tell the host the output is not silent.
        data.outputs[0].silenceFlags = 0;
        return kResultOk;
    }

    // ---- state: all normalized parameter values
    // Restore the settings saved with a project.
    tresult PLUGIN_API setState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian);
        uint32 version = 0, count = 0;
        if (!s.readInt32u (version) || !s.readInt32u (count)) return kResultFalse;
        if (version != kStateVersion) return kResultOk;   // parameter layout changed: keep defaults
        for (uint32 i = 0; i < count; i++) {
            double v;
            if (!s.readDouble (v)) break;
            if (i < kNumParams) { val[i] = std::min (1.0, std::max (0.0, v)); setParamNormalized (i, val[i]); }
        }
        applyParams ();
        return kResultOk;
    }
    // Save the settings: version, number of values, then every normalized value.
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
    // val[] holds the current normalized value of every parameter.
    static const int32 kChunk = 512;
    lood::Engine engine;
    double val[kNumParams];
    float bufL[kChunk], bufR[kChunk];
};

// The plug-in factory: what the host reads when it scans the file. Vendor name, then the class:
// its unique id, category, name, sub-category ("Instrument|Drum"), version and constructor.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kLoodUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Lood - Sub Drums", 0,
                PlugType::kInstrumentDrum, LOOD_VERSION, kVstVersionString, Lood::createInstance)
END_FACTORY
