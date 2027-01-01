// Vettigheid - half-time broken-beat groove generator, VST3 instrument (headless: no editor window).
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "base/source/fstreamer.h"
#include <cstdio>
#include "vettigheid_engine.h"

// WHAT THIS FILE IS
// The engine header knows nothing about VST. This file wraps it as a VST3 plug-in: it declares the
// parameters the host shows as knobs, receives their values, reads tempo and position from the
// host, forwards MIDI notes, and saves and restores the settings with the project.
// It uses SingleComponentEffect, the SDK class that puts the audio processor and the parameter
// controller into one object, which keeps a plug-in without its own window small.

using namespace Steinberg;
using namespace Steinberg::Vst;

#define VETTIGHEID_VERSION "1.3.0"
static const FUID kVettigheidUID (0xA6E41F37, 0x2C9B48D0, 0x95D3E17A, 0x6B08F2C4);

// Parameter ids. Their order is the order in which the host shows them: Maschine puts eight on a
// page. An id must never change meaning between versions, or saved projects and automation break;
// when the layout does change, kStateVersion below is raised.
enum ParamId : ParamID {
    kDensity = 0, kSync, kLock, kVary, kFill, kEvolve, kReturn, kTune,   // page 1: the page's sliders, plus Evolve and Return
    kVolume, kSeed, kBuild, kRun,                                        // page 2
    kLevel0, kLevelLast = kLevel0 + vettig::NV - 1,                        // page 3: voice levels, low drums first
    kSubLen, kSubRel,                                                    // added in 1.1; shown on page 2 (ids stay stable, see initialize)
    kSpare1, kSpare2,                                                    // unused; they fill page 2 so the levels start on page 3
    kNumParams
};
// Default of every parameter, normalized to 0..1 as VST3 requires (the same order as the enum).
// Root has 25 positions (C1..C3): position 12 of 24 = 0.5 is C2. Seed position 1 is the page's default, 2015.
static const double kDefaults[kNumParams] = {
    0.70, 0.50, 0.85, 0.35, 0.60, 0.35, 0.0, 0.5,
    0.7, 0.0, 0.0, 0.0,
    1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0,
    0.5, 0.5,
    0.0, 0.0};
// Written at the start of the saved state. A state saved with another layout is ignored.
static const uint32 kStateVersion = 2;   // 2: the Tune knob (-5..+7 semitones) became Root (25 note names)
static const int kRootNotes = 25;        // C1..C3
// The levels page lists the low drums first; this maps its seven knobs to the engine's voices.
static const int kLevelVoice[vettig::NV] = {vettig::SUB, vettig::TOM, vettig::CLAP, vettig::TICK, vettig::RIM, vettig::HAT, vettig::GHOST};
static const int kReturnBars[5] = {0, 8, 16, 32, 64};

class Vettigheid : public SingleComponentEffect, public IMidiMapping
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Vettigheid); }

    Vettigheid ()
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
        plain (STR16 ("Sync"), kSync);
        plain (STR16 ("Interlock"), kLock);
        plain (STR16 ("Vary"), kVary);
        plain (STR16 ("Fill"), kFill);
        plain (STR16 ("Evolve"), kEvolve);
        // Return: after how many bars the groove snaps back to the seed's original
        auto* ret = new StringListParameter (STR16 ("Return"), kReturn, nullptr, f | ParameterInfo::kIsList);
        ret->appendString (STR16 ("Off"));
        ret->appendString (STR16 ("8 bars"));
        ret->appendString (STR16 ("16 bars"));
        ret->appendString (STR16 ("32 bars"));
        ret->appendString (STR16 ("64 bars"));
        parameters.addParameter (ret);
        // Root: the note the sub drum is tuned to, chosen by name. 25 notes from C1 (32.7 Hz) to C3
        // (130.8 Hz); the default is C2 (65.4 Hz), the pitch measured in the analysed loop. Octaves are
        // numbered the scientific way (A4 = 440 Hz), as on the page, and each entry also shows its
        // frequency, because Maschine itself numbers octaves one lower (it calls 65.4 Hz "C1").
        {
            auto* root = new StringListParameter (STR16 ("Root"), kTune, nullptr, f | ParameterInfo::kIsList);
            static const char* noteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
            for (int n = 0; n < kRootNotes; n++) {
                const double hz = 65.40639132514966 * std::pow (2.0, (n - 12) / 12.0);   // n = 12 is C2
                char text[32]; snprintf (text, sizeof (text), "%s%d %.0fHz", noteNames[n % 12], 1 + n / 12, hz);
                TChar wide[32]; int k = 0; for (; text[k] && k < 31; k++) wide[k] = (TChar)text[k]; wide[k] = 0;
                root->appendString (wide);
            }
            parameters.addParameter (root);
        }
        plain (STR16 ("Volume"), kVolume);
        // Seed 1..128 stands for the page's seeds 2015..2142
        parameters.addParameter (new RangeParameter (STR16 ("Seed"), kSeed, nullptr, 1, 128, 1, 127, f));
        auto* build = new StringListParameter (STR16 ("Build"), kBuild, nullptr, f | ParameterInfo::kIsList);
        build->appendString (STR16 ("Off"));
        build->appendString (STR16 ("On"));
        parameters.addParameter (build);
        auto* run = new StringListParameter (STR16 ("Clock"), kRun, nullptr, f | ParameterInfo::kIsList);
        run->appendString (STR16 ("Host"));
        run->appendString (STR16 ("Free"));
        parameters.addParameter (run);
        // The host shows parameters in the order they are added here, not in the order of their ids. So these
        // two, which got new ids at the end of the enum, can still sit on page 2 without renumbering the rest.
        plain (STR16 ("SubLen"), kSubLen);   // 50 % = as on the page
        plain (STR16 ("SubRel"), kSubRel);   // 50 % = as on the page
        // Maschine shows eight parameters per page with no gaps. Two unused ones complete page 2
        // (Volume, Seed, Build, Clock, SubLen, SubRel, -, -), so the seven levels get page 3 to themselves.
        plain (STR16 ("-"), kSpare1);
        plain (STR16 ("-"), kSpare2);
        static const TChar* names[vettig::NV] = {STR16 ("Sub"), STR16 ("Tom"), STR16 ("Clap"), STR16 ("Tick"),
                                               STR16 ("Rim"), STR16 ("OpenHat"), STR16 ("Shaker")};
        for (int v = 0; v < vettig::NV; v++) plain (names[v], kLevel0 + v);
        // make the host-visible defaults and current values match the engine's
        for (int32 i = 0; i < kNumParams; i++)
            if (Parameter* p = parameters.getParameter (i)) { p->getInfo ().defaultNormalizedValue = kDefaults[i]; p->setNormalized (kDefaults[i]); }
        return kResultOk;
    }

    // MIDI controllers move the knobs: page 1 is CC 12 to 19, and so on. The whole list is in midi_cc.h.
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE { return midicc::find (parameters, bus, cc, id); }
    OBJ_METHODS (Vettigheid, SingleComponentEffect)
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
        vettig::Params& m = engine.p;
        m.density = val[kDensity]; m.sync = val[kSync]; m.lock = val[kLock]; m.vary = val[kVary]; m.fill = val[kFill];
        m.evolve = (float)val[kEvolve];
        m.returnBars = kReturnBars[std::min (4, std::max (0, (int)std::lround (val[kReturn] * 4.0)))];
        m.tune = std::min (12, std::max (-12, (int)std::lround (val[kTune] * (kRootNotes - 1)) - 12));   // list position 0..24 -> -12..+12 semitones from C2
        m.volume = (float)val[kVolume];
        m.seed = 2015 + (int)std::lround (val[kSeed] * 127.0);
        m.build = val[kBuild] > 0.5;
        m.freeRun = val[kRun] > 0.5;
        m.subLen = (float)val[kSubLen]; m.subRel = (float)val[kSubRel];
        for (int k = 0; k < vettig::NV; k++) m.level[kLevelVoice[k]] = (float)val[kLevel0 + k];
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
    vettig::Engine engine;
    double val[kNumParams];
    float bufL[kChunk], bufR[kChunk];
};

// The plug-in factory: what the host reads when it scans the file. Vendor name, then the class:
// its unique id, category, name, sub-category ("Instrument|Drum"), version and constructor.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kVettigheidUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Vettigheid - Breakbeat", 0,
                PlugType::kInstrumentDrum, VETTIGHEID_VERSION, kVstVersionString, Vettigheid::createInstance)
END_FACTORY
