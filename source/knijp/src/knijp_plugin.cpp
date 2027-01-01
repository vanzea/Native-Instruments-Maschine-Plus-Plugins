// Knijp - compressor with fourteen types, VST3 effect (headless: no editor window).
// Copyright (C) 2026 Jeroen van Zutphen. The audio engine is FCompressor by Sean Funk
// (https://github.com/Snipet/FCompressor). Licence of both: GPL-3.0, see LICENSE.
//
// WHAT THIS FILE IS
// fcompressor/fcdsp does the compressing and knows nothing about VST. knijp_model.h decides what each knob
// means for the current compressor type. This file connects both to the host: audio in and out, knobs,
// latency, and saving with the project. SingleComponentEffect is the SDK class that puts the audio
// processor and the parameter controller into one object.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "base/source/fstreamer.h"
#include "knijp_model.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace knijp;

#define KNIJP_VERSION "1.0.2"
static const FUID kKnijpUID (0x7E41B9D2, 0x36AF4C08, 0x9D5217CB, 0xE80F63A4);
static const uint32 kStateVersion = 1;      // raise this when the saved values change

// A knob whose text comes from the model, because it depends on the compressor type.
class Knob : public Parameter
{
public:
    Knob (const Model& m, int id) : model (m)
    {
        UString (info.title, 128).fromAscii (kNames[id]);
        info.id = (ParamID)id; info.stepCount = 0; info.defaultNormalizedValue = valueNormalized = m.get (id);
        info.flags = ParameterInfo::kCanAutomate;
        if (id == kGr) info.flags = ParameterInfo::kIsReadOnly;
        if (id == kBypass) { info.flags = ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass; info.stepCount = 1; }
        if (id == kExtKey || id == kListen || id == kDelta) info.stepCount = 1;
        // These two rebuild the engine and change the latency, so they are not for automation.
        if (id == kQuality || id == kLookMax) { info.flags = ParameterInfo::kNoFlags; info.stepCount = 2; }
        // Lists with a fixed length get real steps, so that one click of an encoder is one item.
        if (id == kPreset) info.stepCount = numPresets () - 1;
        if (id == kType) info.stepCount = numTypes () - 1;
    }
    void toString (ParamValue n, String128 out) const SMTG_OVERRIDE { UString (out, 128).fromAscii (model.text ((int)info.id, n).c_str ()); }
    bool fromString (const TChar*, ParamValue&) const SMTG_OVERRIDE { return false; }       // typing a value isn't supported
private:
    const Model& model;
};

class Knijp : public SingleComponentEffect
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Knijp); }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        const tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        addAudioInput (STR16 ("Stereo In"), SpeakerArr::kStereo);
        addAudioInput (STR16 ("Side Chain"), SpeakerArr::kStereo, kAux, 0);      // off until the host connects it
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        for (int id : kOrder) parameters.addParameter (new Knob (model, id));
        return kResultOk;
    }

    // Stereo in, stereo out, with or without the side chain; 32-bit float audio only.
    tresult PLUGIN_API setBusArrangements (SpeakerArrangement* in, int32 numIns, SpeakerArrangement* out, int32 numOuts) SMTG_OVERRIDE
    {
        const bool ok = numIns >= 1 && numIns <= 2 && numOuts == 1 && in[0] == SpeakerArr::kStereo && out[0] == SpeakerArr::kStereo && (numIns == 1 || in[1] == SpeakerArr::kStereo);
        return ok ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API canProcessSampleSize (int32 s) SMTG_OVERRIDE { return s == kSample32 ? kResultTrue : kResultFalse; }
    uint32 PLUGIN_API getLatencySamples () SMTG_OVERRIDE { return (uint32)fcdsp::EngineHost::latencyFor (wanted ()); }
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return getLatencySamples (); }      // a compressor adds no sound of its own

    tresult PLUGIN_API setActive (TBool state) SMTG_OVERRIDE
    {
        if (state) { configure (); engine.reset (); }
        return kResultOk;
    }
    tresult PLUGIN_API setProcessing (TBool) SMTG_OVERRIDE { return kResultOk; }

    // The audio callback: called by the host for every block of samples.
    tresult PLUGIN_API process (ProcessData& data) SMTG_OVERRIDE
    {
        // 1. Knob movements since the last block (the last point of each queue is used). Preset goes first,
        //    then Type, then the rest: a knob in the same block wins over the preset.
        if (IParameterChanges* pc = data.inputParameterChanges) {
            const int32 n = pc->getParameterCount ();
            for (int pass = 0; pass < 3; pass++)
                for (int32 i = 0; i < n; i++) {
                    IParamValueQueue* q = pc->getParameterData (i); if (!q) continue;
                    const int id = (int)q->getParameterId (), turn = id == kPreset ? 0 : id == kType ? 1 : 2; const int32 pts = q->getPointCount ();
                    int32 off; ParamValue v;
                    if (turn == pass && pts > 0 && q->getPoint (pts - 1, off, v) == kResultTrue) model.set (id, v);
                }
        }
        // 2. Tell the host about knobs that a preset or another type moved.
        if (data.outputParameterChanges)
            if (const uint32_t moved = model.changedAudio.exchange (0)) for (int i = 0; i < kNumAll; i++) if (moved >> i & 1) send (data, i, model.get (i));
        // 3. Quality and Look Max need another engine layout. A host normally restarts the plug-in for that
        //    (see setParamNormalized); if it doesn't, do it here. That can give one short click.
        if (!(sameSetup ())) configure ();
        if (data.numSamples <= 0 || data.numInputs < 1 || data.numOutputs < 1 || data.inputs[0].numChannels < 1 || data.outputs[0].numChannels < 1
            || !data.inputs[0].channelBuffers32 || !data.outputs[0].channelBuffers32) return kResultOk;
        // 4. Compress. The engine accepts any block length, and output on top of input.
        fcdsp::ProcessIo io;
        io.in = data.inputs[0].channelBuffers32; io.numIn = std::min<int32> (2, data.inputs[0].numChannels);
        io.out = data.outputs[0].channelBuffers32; io.numOut = std::min<int32> (2, data.outputs[0].numChannels);
        if (data.numInputs > 1 && data.inputs[1].numChannels > 0 && data.inputs[1].channelBuffers32) { io.key = data.inputs[1].channelBuffers32; io.numKey = std::min<int32> (2, data.inputs[1].numChannels); }
        io.n = data.numSamples;
        engine.process (io, model.block ());
        data.outputs[0].silenceFlags = 0;
        // 5. The gain reduction meter: the last knob of page 4. It holds the deepest value for a moment.
        fcdsp::UiFrame f;
        if (engine.readUiFrame (f)) {
            const float now = std::max (std::fabs (f.blockMaxGrDb[0]), std::fabs (f.blockMaxGrDb[1]));
            meter = std::max (now, meter - (float)(20.0 * data.numSamples / processSetup.sampleRate));
            const double n = std::min (1.0, std::max (0.0, meter / Model::kGrRange));
            if (std::fabs (n - sent) > .1 / Model::kGrRange && data.outputParameterChanges) { send (data, kGr, n); sent = n; }
        }
        return kResultOk;
    }

    // ---- state: version, number of values, then the values (see Model::save)
    tresult PLUGIN_API setState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian); uint32 version = 0, count = 0;
        if (!s.readInt32u (version) || !s.readInt32u (count)) return kResultFalse;
        if (version != kStateVersion || count != (uint32)Model::kStateValues) return kResultOk;   // another layout: keep defaults
        double v[Model::kStateValues]; for (double& x : v) if (!s.readDouble (x)) return kResultFalse;
        model.restore (v); model.changedCtrl = 0;
        for (int i = 0; i < kNumAll; i++) SingleComponentEffect::setParamNormalized ((ParamID)i, model.get (i));
        engine.requestSnap ();      // take the new values at once, without gliding to them
        return kResultOk;
    }
    tresult PLUGIN_API getState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian); double v[Model::kStateValues]; model.save (v);
        s.writeInt32u (kStateVersion); s.writeInt32u ((uint32)Model::kStateValues); for (double x : v) s.writeDouble (x);
        return kResultOk;
    }

    // The host sets a value through the controller interface (its knobs, not the audio thread).
    tresult PLUGIN_API setParamNormalized (ParamID tag, ParamValue value) SMTG_OVERRIDE
    {
        const uint32 latency = getLatencySamples ();
        if (tag < (ParamID)kNumAll) model.set ((int)tag, value);
        const tresult res = SingleComponentEffect::setParamNormalized (tag, value);
        int32 flags = 0;
        if (const uint32_t moved = model.changedCtrl.exchange (0)) {      // a preset or type moved other knobs
            for (int i = 0; i < kNumAll; i++) if (moved >> i & 1) SingleComponentEffect::setParamNormalized ((ParamID)i, model.get (i));
            flags |= kParamValuesChanged;
        }
        if (getLatencySamples () != latency) flags |= kLatencyChanged;
        if (flags && componentHandler) componentHandler->restartComponent (flags);
        return res;
    }

private:
    static void send (ProcessData& data, int id, double v) { int32 qi, pi; if (IParamValueQueue* q = data.outputParameterChanges->addParameterData ((ParamID)id, qi)) q->addPoint (0, v, pi); }
    // The engine layout that the knobs and the host ask for.
    fcdsp::HostConfig wanted () const
    {
        fcdsp::HostConfig c; c.fs = processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000; c.maxBlock = std::max<int32> (32, processSetup.maxSamplesPerBlock);
        c.quality = model.quality (); c.budget = model.budget (); c.keyChans = 2; return c;
    }
    bool sameSetup () const { const auto w = wanted (); return ready && w.fs == have.fs && w.maxBlock == have.maxBlock && w.quality == have.quality && w.budget == have.budget; }
    void configure ()
    {
        if (sameSetup ()) return;
        have = wanted (); engine.configure (have, model.block ());
        if (!ready) engine.setUiAttached (true);                 // switches the reduction meter on
        ready = true;
    }
    Model model;
    fcdsp::EngineHost engine;
    fcdsp::HostConfig have;
    bool ready = false;
    float meter = 0; double sent = 0;
};

// The plug-in factory: what the host reads when it scans the file.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kKnijpUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Knijp - Compressor", 0,
                PlugType::kFxDynamics, KNIJP_VERSION, kVstVersionString, Knijp::createInstance)
END_FACTORY
