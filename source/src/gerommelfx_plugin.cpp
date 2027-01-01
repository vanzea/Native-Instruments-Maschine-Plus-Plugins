// GerommelFX - rumble from a kick that is already there, VST3 effect (headless: no window).
//
// WHAT THIS FILE IS
// gerommelfx_player.h makes the sound and knows nothing about VST. This file wraps it as an effect: it declares
// the knobs, receives their values, reads tempo and position from the host, and saves the settings with the
// project. SingleComponentEffect is the SDK class that puts the audio processor and the parameter controller
// into one object.
//
// THE PRESET KNOB
// The presets are those of Gerommel. Here they leave alone: Volume, Freeze, Duck By, Gain, Listen and Bypass.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "base/source/fstreamer.h"
#include "gerommelfx_player.h"
#include <atomic>
#include <cstdio>
#include <memory>
#include <string>
#if defined(__SSE2__)
#include <xmmintrin.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace gerommel;

#define GEROMMELFX_VERSION "1.0.2"
static const FUID kGerommelFxUID (0x83F6B21E, 0x1D7A4C95, 0xBE40D953, 0x6A17E8C2);
// A parameter's id is its place in the lists in gerommel_engine.h and gerommelfx_player.h. An id must never change meaning between versions, because
// projects refer to it.
static const uint32 kStateVersion = 1;

static double defaultOf (int id) { return fxNorm (id, id == pVolume ? kFxVolume : fxDef (id).def); }

// What the display shows for a knob position.
static std::string textOf (int id, double n)
{
    const Def& d = fxDef (id); const double v = fxPlain (id, n); char s[40]; const std::string u = d.unit;
    if (id == pPreset) return kPresets[(int)v].name;
    if (d.curve == LIST) { size_t at = 0; for (int i = 0; i < (int)v; i++) at = u.find ('|', at) + 1; return u.substr (at, u.find ('|', at) - at); }
    if (id == pVolume && v <= -39.9) return "Off";
    if (id == xListen && v > 19900) return "Everything";
    if (id == pTiming) { snprintf (s, sizeof (s), "%+.0f ms", std::fabs (v) < .5 ? 0.0 : v); return s; }
    if (u == "Hz" && v >= 1000) { snprintf (s, sizeof (s), "%.1f kHz", v / 1000); return s; }
    if (u == "s") { if (v < 1) snprintf (s, sizeof (s), "%.0f ms", v * 1000); else snprintf (s, sizeof (s), "%.2f s", v); }
    else if (u == "st" || u == "dB") snprintf (s, sizeof (s), "%+.1f %s", v, d.unit);
    else snprintf (s, sizeof (s), "%.0f %s", v, d.unit);
    return s;
}

class Knob : public Parameter
{
public:
    explicit Knob (int id)
    {
        UString (info.title, 128).fromAscii (fxDef (id).name);
        info.id = (ParamID)id; info.flags = ParameterInfo::kCanAutomate | (id == xBypass ? ParameterInfo::kIsBypass : 0) | (fxDef (id).curve == LIST ? ParameterInfo::kIsList : 0);
        // lists have real steps, so that one click of an encoder is one step
        info.stepCount = fxDef (id).curve == LIST ? (int32)(fxDef (id).hi - fxDef (id).lo) : 0;
        info.defaultNormalizedValue = valueNormalized = defaultOf (id);
    }
    void toString (ParamValue n, String128 out) const SMTG_OVERRIDE { UString (out, 128).fromAscii (textOf ((int)info.id, n).c_str ()); }
    bool fromString (const TChar*, ParamValue&) const SMTG_OVERRIDE { return false; }      // typing a value isn't supported
};

class GerommelFx : public SingleComponentEffect
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new GerommelFx); }
    GerommelFx () : engine (new FxPlayer)
    {
        for (int i = 0; i < kNumFx; i++) val[i] = defaultOf (i);
        processContextRequirements.needTempo ().needProjectTimeMusic ().needTransportState ();
    }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        const tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        addAudioInput (STR16 ("Stereo In"), SpeakerArr::kStereo);
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        for (int i = 0; i < kNumFx; i++) parameters.addParameter (new Knob (i));
        return kResultOk;
    }
    // Only "stereo in, stereo out" is supported; 32-bit float audio only.
    tresult PLUGIN_API setBusArrangements (SpeakerArrangement* inputs, int32 numIns, SpeakerArrangement* outputs, int32 numOuts) SMTG_OVERRIDE
    {
        return numIns == 1 && numOuts == 1 && inputs[0] == SpeakerArr::kStereo && outputs[0] == SpeakerArr::kStereo ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API canProcessSampleSize (int32 s) SMTG_OVERRIDE { return s == kSample32 ? kResultTrue : kResultFalse; }
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return kInfiniteTail; }      // Freeze holds the rumble for as long as it is on
    tresult PLUGIN_API setupProcessing (ProcessSetup& setup) SMTG_OVERRIDE { engine->setSampleRate (setup.sampleRate); return SingleComponentEffect::setupProcessing (setup); }
    tresult PLUGIN_API setActive (TBool state) SMTG_OVERRIDE { if (state) { applyParams (); engine->setSampleRate (processSetup.sampleRate); } return kResultOk; }
    tresult PLUGIN_API setProcessing (TBool) SMTG_OVERRIDE { return kResultOk; }

    static int presetIndex (double n) { return (int)fxPlain (pPreset, n); }
    void takePreset (int g) { loaded = g; double v[kNumParams]; presetValues (g, v); for (int i = 0; i < kNumFx; i++) if (fxInPreset (i)) val[i] = fxNorm (i, v[i]); }
    void applyParams () { for (int i = 0; i < kNumFx; i++) engine->set (i, fxPlain (i, val[i])); }

    // The audio callback: called by the host for every block of samples.
    tresult PLUGIN_API process (ProcessData& data) SMTG_OVERRIDE
    {
        // 1. Knob movements since the last block (the last point of each queue is used). Preset goes first:
        //    other knobs in the same block then win over it.
        if (IParameterChanges* pc = data.inputParameterChanges) {
            const int32 n = pc->getParameterCount ();
            for (int pass = 0; pass < 2; pass++)
                for (int32 i = 0; i < n; i++) {
                    IParamValueQueue* q = pc->getParameterData (i); if (!q) continue;
                    const ParamID id = q->getParameterId (); const int32 pts = q->getPointCount (); int32 off; ParamValue v;
                    if (id >= (ParamID)kNumFx || (id == pPreset) != (pass == 0) || pts < 1 || q->getPoint (pts - 1, off, v) != kResultTrue) continue;
                    val[id] = v;
                    if (id == pPreset && presetIndex (v) != audioPreset) {
                        audioPreset = presetIndex (v);
                        if (loaded != audioPreset) takePreset (audioPreset);      // unless setParamNormalized below was first
                        announce = true;
                    }
                }
        }
        // 2. Tell the host about the knobs a preset moved.
        if (announce.exchange (false) && data.outputParameterChanges)
            for (int i = 0; i < kNumFx; i++) if (fxInPreset (i)) { int32 qi, pi; if (IParamValueQueue* q = data.outputParameterChanges->addParameterData ((ParamID)i, qi)) q->addPoint (0, val[i], pi); }
        applyParams ();
        if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 2 || !data.outputs[0].channelBuffers32) return kResultOk;
        // 3. Tempo and position.
        bool playing = false; double ppq = 0, tempo = 120;
        if (ProcessContext* c = data.processContext) {
            if (c->state & ProcessContext::kTempoValid) tempo = c->tempo;
            if ((c->state & ProcessContext::kPlaying) && (c->state & ProcessContext::kProjectTimeMusicValid)) { playing = true; ppq = c->projectTimeMusic; }
        }
        // 4. Render.
#if defined(__SSE2__)
        // Numbers too small to hear count as zero, or they would slow the processor down.
        const unsigned int csr = _mm_getcsr (); _mm_setcsr (csr | 0x8040);
#endif
        float** in = data.numInputs > 0 && data.inputs[0].numChannels >= 2 ? data.inputs[0].channelBuffers32 : nullptr;
        engine->process (in ? in[0] : nullptr, in ? in[1] : nullptr, data.outputs[0].channelBuffers32[0], data.outputs[0].channelBuffers32[1], data.numSamples, playing, ppq, tempo);
#if defined(__SSE2__)
        _mm_setcsr (csr);
#endif
        data.outputs[0].silenceFlags = 0;
        return kResultOk;
    }

    // ---- state: version, number of values, every normalized value
    tresult PLUGIN_API setState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian); uint32 version = 0, count = 0;
        if (!s.readInt32u (version) || !s.readInt32u (count)) return kResultFalse;
        if (version != kStateVersion || count != (uint32)kNumFx) return kResultOk;      // another layout: keep defaults
        double v[kNumFx]; for (double& x : v) { if (!s.readDouble (x)) return kResultFalse; x = x >= 0 && x <= 1 ? x : 0; }
        loaded = audioPreset = controlPreset = presetIndex (v[pPreset]);                         // restoring is not choosing a preset
        for (int i = 0; i < kNumFx; i++) setParamNormalized ((ParamID)i, v[i]);
        return kResultOk;
    }
    tresult PLUGIN_API getState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian); s.writeInt32u (kStateVersion); s.writeInt32u (kNumFx);
        for (int i = 0; i < kNumFx; i++) s.writeDouble (val[i]);
        return kResultOk;
    }
    // The host sets a value through the controller interface (its knobs, not the audio thread).
    tresult PLUGIN_API setParamNormalized (ParamID tag, ParamValue value) SMTG_OVERRIDE
    {
        if (tag < (ParamID)kNumFx) val[tag] = value;
        const tresult res = SingleComponentEffect::setParamNormalized (tag, value);
        if (tag == pPreset && presetIndex (value) != controlPreset) {
            controlPreset = presetIndex (value);
            if (loaded != controlPreset) takePreset (controlPreset);                          // unless process() was first
            for (int i = 0; i < kNumFx; i++) if (fxInPreset (i)) SingleComponentEffect::setParamNormalized ((ParamID)i, val[i]);
            if (componentHandler) componentHandler->restartComponent (kParamValuesChanged);
        }
        return res;
    }
private:
    std::unique_ptr<FxPlayer> engine; 
    double val[kNumFx];                // current normalized value of every parameter
    // A host may report a preset change on the audio side, on the controller side, or on both. Each side
    // remembers what it last saw; "loaded" is the preset whose values were last put into val[].
    std::atomic<int> audioPreset {0}, controlPreset {0}, loaded {0};
    std::atomic<bool> announce {false};
};

// The plug-in factory: what the host reads when it scans the file.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kGerommelFxUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "GerommelFX - Rumble", 0,
                PlugType::kFxDistortion, GEROMMELFX_VERSION, kVstVersionString, GerommelFx::createInstance)
END_FACTORY
