// Dreun - kick drum synthesizer, VST3 instrument (headless: no editor window).
//
// WHAT THIS FILE IS
// dreun_engine.h makes the sound and knows nothing about VST. This file wraps it as a VST3 plug-in:
// it declares the parameters the host shows as knobs, receives their values, forwards MIDI notes
// and the transport to the engine, and saves and restores the settings with the project.
// It uses SingleComponentEffect, the SDK class that puts the audio processor and the parameter
// controller into one object.
//
// THE PRESET KNOB
// Unlike the other knobs, Preset changes other parameters. The host has to hear about that, or its
// knobs would show old values. So a preset change is (1) applied to all values, (2) announced through
// the processor's outgoing parameter queue, and (3) announced with restartComponent. Which of the two
// a host listens to differs; the sound is right in either case. Loading a project never triggers it.
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "base/source/fstreamer.h"
#include "dreun_engine.h"
#include <atomic>
#include <cstdio>

using namespace Steinberg;
using namespace Steinberg::Vst;

#define DREUN_VERSION "1.1.0"
static const FUID kDreunUID (0xC3582D9E, 0x71AF4B06, 0x8E4D13B7, 0xF260A95C);

// Parameter ids: 0..kNumSound-1 are the sound parameters in the order of dreun::Id; the ones below
// come after them. An id must never change meaning between versions, or saved projects break.
enum ParamId : ParamID {
    kPreset = 200, kVolume, kVelVar, kGroove, kLimiter,
    kSpare0 = 220,                     // unused slots that complete a page of eight
};
static const int kNumGlobal = 5;       // kPreset .. kLimiter
static const int kNumStored = dreun::kNumSound + kNumGlobal;
static const uint32 kStateVersion = 1;

// Position in val[] of a parameter id, or -1.
static int slotOf (ParamID id)
{
    if (id < (ParamID)dreun::kNumSound) return (int)id;
    if (id >= kPreset && id < kPreset + (ParamID)kNumGlobal) return dreun::kNumSound + (int)(id - kPreset);
    return -1;
}

// The knob pages, eight per page, in the order the host shows them. -1 = unused.
using namespace dreun;
static const int kPages[][8] = {
    {kPreset, osc1_pitch, osc1_decay, sw_depth, sw_time, n1_level, sat_drive, kVolume},                      // 1 main
    {vel_level, vel_noise, vel_decay, vel_depth, kVelVar, choke, kGroove, kLimiter},                         // 2 playing
    {osc1_level, osc1_attack, osc1_hold, osc1_delay, osc1_curve, osc1_break_level, osc1_break_time, osc1_phase},   // 3 body
    {sw_shape, sw_knee, sw_hold, sw_drift, sw_drift_time, sw_bounce, transpose, key_track},                  // 4 pitch
    {osc2_level, osc2_fixed, osc2_ratio, osc2_hz, osc2_decay, osc2_curve, osc2_sweep, -1},                   // 5 oscillator 2
    {tx_saw, tx_fold, tx_square, tx_triangle, tx_selffm, tx_sync, tx_bits, tx_mix},                          // 6 texture
    {kn_depth, kn_decay, kn_ratio, kn_sweep, knock2, tex2, -1, -1},                                          // 7 knock
    {n1_tone, n1_decay, n1_filter, n1_freq, n1_slope, n1_q, -1, -1},                                         // 8 click
    {n2_level, n2_tone, n2_decay, n2_filter, n2_freq, n2_q, -1, -1},                                         // 9 tail
    {sh_level, sh_pitch, sh_damping, sh_decay, sh_tone, sh_predelay, sh_pitchenv, shell_dir},                // 10 shell
    {sh_r1on, sh_r2on, sh_r3on, shell_r2, shell_r3, -1, -1, -1},                                             // 11 shell modes
    {hpf_f, eq1_f, eq1_g, eq1_q, eq2_f, eq2_g, eq2_q, lpf_f},                                                // 12 EQ
    {hpf_slope, lpf_slope, fe_depth, fe_decay, chain, sat_shape, sat_mix, out_level},                        // 13 filter and drive
};

static void widen (const char* s, String128 out) { int k = 0; for (; s[k] && k < 127; k++) out[k] = (TChar)s[k]; out[k] = 0; }

// A knob of the page: its own curve (skew) and the page's way of writing numbers.
class PageKnob : public Parameter
{
public:
    PageKnob (const Def& def, ParamID id) : d (def)
    {
        String128 t, u; widen (d.label, t); widen (d.unit, u);
        UString (info.title, 128).assign (t); UString (info.units, 128).assign (u);
        info.id = id; info.flags = ParameterInfo::kCanAutomate; info.stepCount = d.whole ? (int32)(d.max - d.min) : 0;
        info.defaultNormalizedValue = valueNormalized = toNorm (d, d.def);
    }
    void toString (ParamValue n, String128 out) const SMTG_OVERRIDE
    {
        const double v = dreun::toPlain (d, n), a = std::fabs (v); char s[32];
        snprintf (s, sizeof (s), "%.*f", d.whole || a >= 99.95 ? 0 : a >= 9.995 ? 1 : 2, v); widen (s, out);
    }
    bool fromString (const TChar* text, ParamValue& n) const SMTG_OVERRIDE
    {
        double v; if (!UString (const_cast<TChar*> (text), 128).scanFloat (v)) return false;
        n = toNorm (d, v); return true;
    }
    ParamValue toPlain (ParamValue n) const SMTG_OVERRIDE { return dreun::toPlain (d, n); }
    ParamValue toNormalized (ParamValue v) const SMTG_OVERRIDE { return toNorm (d, v); }
private:
    const Def& d;
};

class Dreun : public SingleComponentEffect, public IMidiMapping
{
public:
    // The factory at the bottom of the file calls this to make an instance.
    static FUnknown* createInstance (void*) { return static_cast<IAudioProcessor*> (new Dreun); }

    Dreun ()
    {
        for (int i = 0; i < kNumSound; i++) val[i] = defaultOf (i);
        for (int i = 0; i < kNumGlobal; i++) val[kNumSound + i] = defaultOf (kPreset + i);
        for (double& u : used) u = -1;      // forces the first conversion
        processContextRequirements.needTempo ().needProjectTimeMusic ().needTransportState ();
    }

    // Default knob position. Volume: -6 dB on a scale of -40..+6.
    static double defaultOf (ParamID id)
    {
        if (id < (ParamID)kNumSound) return listOrKnob (kDefs[id], kDefs[id].def);
        return id == kVolume ? 34.0 / 46.0 : id == kLimiter ? 1.0 : 0.0;
    }
    static double listOrKnob (const Def& d, double plain) { return d.nOpt ? plain / (d.nOpt - 1) : toNorm (d, plain); }

    // Called once after creation: declare the buses and the parameters.
    tresult PLUGIN_API initialize (FUnknown* context) SMTG_OVERRIDE
    {
        tresult r = SingleComponentEffect::initialize (context);
        if (r != kResultOk) return r;
        addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
        addEventInput (STR16 ("Event In"), 1);
        const int32 f = ParameterInfo::kCanAutomate;
        auto list = [&] (const char* title, ParamID id, const char* const* names, int count) {
            String128 t; widen (title, t);
            auto* p = new StringListParameter (t, id, nullptr, f | ParameterInfo::kIsList);
            for (int k = 0; k < count; k++) { String128 s; widen (names[k], s); p->appendString (s); }
            return parameters.addParameter (p);
        };
        static const char* onOff[] = {"Off", "On"}; static const char* grooves[] = {"Off", "4 on floor"};
        const char* presetNames[kNumPresets]; for (int k = 0; k < kNumPresets; k++) presetNames[k] = kPresets[k].name;
        // The host shows parameters in the order in which they are added, so go through the pages.
        int spare = 0;
        for (auto& page : kPages) for (int id : page) {
            if (id < 0) { auto* p = new RangeParameter (STR16 ("-"), kSpare0 + spare++, nullptr, 0, 1, 0, 0, f); p->setPrecision (0); parameters.addParameter (p); }
            else if (id == kPreset) list ("Preset", id, presetNames, kNumPresets);
            else if (id == kVolume) { auto* p = new RangeParameter (STR16 ("Volume"), id, STR16 ("dB"), -40, 6, -6, 0, f); p->setPrecision (1); parameters.addParameter (p); }
            else if (id == kVelVar) { auto* p = new RangeParameter (STR16 ("Vel Var"), id, nullptr, 0, 80, 0, 0, f); p->setPrecision (0); parameters.addParameter (p); }
            else if (id == kGroove) list ("Groove", id, grooves, 2);
            else if (id == kLimiter) list ("Limiter", id, onOff, 2);
            else if (kDefs[id].nOpt) list (kDefs[id].label, id, kDefs[id].opt, kDefs[id].nOpt);
            else parameters.addParameter (new PageKnob (kDefs[id], id));
            // make the host-visible default and current value match the engine's
            if (id >= 0) if (Parameter* p = parameters.getParameter (id)) { p->getInfo ().defaultNormalizedValue = defaultOf (id); p->setNormalized (defaultOf (id)); }
        }
        return kResultOk;
    }

    // MIDI controllers move the knobs: page 1 is CC 12 to 19, and so on to page 8; CC 102 to 117 are pages 12 and 13. See midi_cc.h.
    tresult PLUGIN_API getMidiControllerAssignment (int32 bus, int16, CtrlNumber cc, ParamID& id) SMTG_OVERRIDE { return midicc::find (parameters, bus, cc, id, 12, 13); }
    OBJ_METHODS (Dreun, SingleComponentEffect)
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
    // A kick lasts four seconds at most.
    uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return (uint32) (4.0 * (processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000.0)); }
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

    // Put the knob positions of a preset into val[]. The global knobs (Volume and page 2's Vel Var,
    // Groove, Limiter) are not part of a preset.
    void takePreset (int index)
    {
        loaded = index;
        double plain[kNumSound]; loadPreset (index, plain);
        for (int i = 0; i < kNumSound; i++) val[i] = listOrKnob (kDefs[i], plain[i]);
    }

    // Convert the knob positions that changed since the last block to the engine's plain values.
    void applyParams ()
    {
        for (int i = 0; i < kNumStored; i++) {
            const double n = val[i];
            if (n == used[i]) continue;
            used[i] = n;
            if (i < kNumSound) engine.p[i] = dreun::toPlain (kDefs[i], n);
            else switch (kPreset + (ParamID)(i - kNumSound)) {
                case kVolume: engine.volume = std::pow (10.0, (n * 46.0 - 40.0) / 20.0); break;
                case kVelVar: engine.velVar = n * 80.0; break;
                case kGroove: engine.groove = n > 0.5; break;
                case kLimiter: engine.limiter = n > 0.5; break;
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
                    const ParamID id = q->getParameterId (); const int slot = slotOf (id); const int32 pts = q->getPointCount ();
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
            for (int i = 0; i < kNumSound; i++) { int32 qi, pi; if (IParamValueQueue* q = data.outputParameterChanges->addParameterData ((ParamID)i, qi)) q->addPoint (0, val[i], pi); }
        applyParams ();
        // 3. MIDI: every note-on is a kick. Note-offs do nothing: a kick always plays to its end.
        if (IEventList* ev = data.inputEvents) {
            const int32 n = ev->getEventCount ();
            for (int32 i = 0; i < n; i++) {
                Event e;
                if (ev->getEvent (i, e) == kResultOk && e.type == Event::kNoteOnEvent && e.noteOn.velocity > 0.f)
                    engine.noteOn (e.noteOn.pitch, e.noteOn.velocity, e.sampleOffset);
            }
        }
        if (data.numSamples <= 0 || data.numOutputs < 1 || data.outputs[0].numChannels < 1 || !data.outputs[0].channelBuffers32)
            return kResultOk;
        // 4. Transport, for Groove.
        bool playing = false; double ppq = 0, tempo = 120;
        if (ProcessContext* c = data.processContext) {
            if (c->state & ProcessContext::kTempoValid) tempo = c->tempo;
            if ((c->state & ProcessContext::kPlaying) && (c->state & ProcessContext::kProjectTimeMusicValid)) { playing = true; ppq = c->projectTimeMusic; }
        }
        // 5. Render, in chunks so that any host block size works.
        float* l = data.outputs[0].channelBuffers32[0];
        float* r = data.outputs[0].numChannels > 1 ? data.outputs[0].channelBuffers32[1] : nullptr;
        const double ppqPerSample = tempo / (60.0 * (processSetup.sampleRate > 0 ? processSetup.sampleRate : 48000.0));
        bool sound = false; int32 done = 0;
        while (done < data.numSamples) {
            const int32 n = std::min<int32> (Engine::kMax, data.numSamples - done);
            sound |= engine.process (bufL, bufR, n, playing, ppq + done * ppqPerSample, tempo);
            memcpy (l + done, bufL, n * sizeof (float));
            if (r) memcpy (r + done, bufR, n * sizeof (float));
            done += n;
        }
        data.outputs[0].silenceFlags = sound ? 0 : (r ? 3 : 1);   // between kicks the output is truly silent
        return kResultOk;
    }

    // ---- state: version, number of values, then every normalized value. A later version may add
    // values at the end only for global knobs; that needs a new kStateVersion.
    tresult PLUGIN_API setState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian);
        uint32 version = 0, count = 0;
        if (!s.readInt32u (version) || !s.readInt32u (count)) return kResultFalse;
        if (version != kStateVersion || count != (uint32)kNumStored) return kResultOk;   // another layout: keep defaults
        double v[kNumStored];
        for (double& x : v) { if (!s.readDouble (x)) return kResultFalse; x = x == x ? std::min (1.0, std::max (0.0, x)) : 0.0; }
        loaded = audioPreset = controlPreset = presetIndex (v[slotOf (kPreset)]);   // restoring is not choosing a preset
        for (int i = 0; i < kNumStored; i++) setParamNormalized (i < kNumSound ? (ParamID)i : kPreset + (ParamID)(i - kNumSound), v[i]);
        return kResultOk;
    }
    tresult PLUGIN_API getState (IBStream* state) SMTG_OVERRIDE
    {
        if (!state) return kResultFalse;
        IBStreamer s (state, kLittleEndian);
        s.writeInt32u (kStateVersion);
        s.writeInt32u (kNumStored);
        for (int i = 0; i < kNumStored; i++) s.writeDouble (val[i]);
        return kResultOk;
    }

    // The host sets a value through the controller interface (its knobs, not the audio thread).
    tresult PLUGIN_API setParamNormalized (ParamID tag, ParamValue value) SMTG_OVERRIDE
    {
        const int slot = slotOf (tag);
        if (slot >= 0) val[slot] = value;
        const tresult res = SingleComponentEffect::setParamNormalized (tag, value);
        if (tag == kPreset && presetIndex (value) != controlPreset) {
            controlPreset = presetIndex (value);
            if (loaded != controlPreset) takePreset (controlPreset);          // unless process() was first
            for (int i = 0; i < kNumSound; i++) SingleComponentEffect::setParamNormalized (i, val[i]);
            if (componentHandler) componentHandler->restartComponent (kParamValuesChanged);
        }
        return res;
    }

private:
    Engine engine;
    double val[kNumStored];          // current normalized value of every parameter
    double used[kNumStored];         // the values the engine has already been given
    // A host may report a preset change on the audio side, on the controller side, or on both. Each side
    // remembers what it last saw; "loaded" is the preset whose values were last put into val[].
    std::atomic<int> audioPreset {0}, controlPreset {0}, loaded {0};
    std::atomic<bool> announce {false};
    float bufL[Engine::kMax], bufR[Engine::kMax];
};

// The plug-in factory: what the host reads when it scans the file.
BEGIN_FACTORY_DEF ("MrJeroen", "", "")
    DEF_CLASS2 (INLINE_UID_FROM_FUID (kDreunUID), PClassInfo::kManyInstances, kVstAudioEffectClass, "Dreun - Kick", 0,
                PlugType::kInstrumentDrum, DREUN_VERSION, kVstVersionString, Dreun::createInstance)
END_FACTORY
