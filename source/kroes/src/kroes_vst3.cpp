// KROES for Linux - the KROES engine as a VST3 instrument without an editor, for Linux x86-64 hosts and the Maschine+
// (Settings > ADVANCED > Custom VSTs). The knobs and what they do: kroes_layout.h.
//
// Threads, as in the KROES plug-in for the Mac:
//   - the host's UI thread sets the plug-in up, saves and restores it, and asks for the knobs' text;
//   - the audio thread runs process(): the notes, the knob moves, the engine;
//   - a builder thread here turns the chosen preset and the shape and effects knobs into a program for the engine
//     (mostly a copy of the patch's values; prints and impulse responses come from the engine's cache, so only the
//     first use of some presets takes a few hundred milliseconds) and stages it.
// The engine swaps a staged program in at the start of a block, without stopping. When only the knobs changed, the
// notes that are sounding follow them; after a new preset they ring on as they were. Notes that arrive while a new
// preset is still being built wait for it (a few milliseconds; at most a quarter of a second), so the first note
// after a preset change already plays the new preset.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "midi_cc.h"

// The SDK is built with RELEASE defined (its debug code off); its headers are read by now, and the engine has an
// envelope stage of that name.
#undef RELEASE
#include "kroes_layout.h"

#define KROES_VERSION "1.3.0"

// the factory library (resources/library.json), built into the plug-in by build.sh
extern "C" const char kroes_library_json[];
extern "C" const char kroes_library_json_end[];

namespace kroes_vst3 {

using namespace Steinberg;
using namespace Steinberg::Vst;

static const FUID kClassId(0xFD4BBC06, 0x9BB34A8E, 0x9CD4CE99, 0xD203B895);
constexpr uint32 kStateMagic = 0x4B524F53;   // "KROS"
constexpr uint32 kStateVersion = 1;          // the knob layout of kroes_layout.h; raised when it changes

// parsed once per process and shared by every instance (a few tens of milliseconds)
static const kl::Library& library() {
  static const kl::Library L = kl::Library::load(kroes_library_json, (size_t)(kroes_library_json_end - kroes_library_json));
  return L;
}

static void copy16(String128 dst, const std::string& s) {   // (the names are ASCII)
  size_t i = 0;
  for (; i < s.size() && i < 127; i++) dst[i] = (char16)(unsigned char)s[i];
  dst[i] = 0;
}

class Plugin;

// a knob whose text comes from kroes_layout.h (the preset's name, a macro's name and position, dB, semitones)
class Knob : public Parameter {
 public:
  Knob(const ParameterInfo& info, const Plugin* owner) : Parameter(info), owner_(owner) {}
  void toString(ParamValue v, String128 out) const override;
  bool fromString(const TChar* s, ParamValue& v) const override;
 private:
  const Plugin* owner_;
};

class Plugin : public SingleComponentEffect, public IMidiMapping {
 public:
  Plugin() : engine_(48000, 512) {
    const kl::Library& L = library();
    for (int i = 0; i < kl::NUM_PARAMS; i++) val_[i].store(L.defaultNorm(i));
  }
  static FUnknown* createInstance(void*) { return (IAudioProcessor*)new Plugin(); }

  // ------------------------------------------------------------------------------------------ set-up
  tresult PLUGIN_API initialize(FUnknown* context) override {
    const tresult r = SingleComponentEffect::initialize(context);
    if (r != kResultOk) return r;
    addAudioOutput(STR16("Stereo Out"), SpeakerArr::kStereo);   // an instrument: no audio input
    addEventInput(STR16("MIDI In"), 16);
    processContextRequirements.needTempo();   // synced echoes, LFOs and step patterns follow the host's tempo
    const kl::Library& L = library();
    for (int id = 0; id < kl::NUM_PARAMS; id++) {
      const kl::ParamDef d = kl::def(id);
      ParameterInfo info{};
      info.id = (ParamID)id;
      copy16(info.title, d.title); copy16(info.shortTitle, d.shortTitle); info.units[0] = 0;   // (the units are in the text)
      info.stepCount = L.stepsOf(id);
      info.defaultNormalizedValue = L.defaultNorm(id);
      info.unitId = kRootUnitId;
      info.flags = (d.automate ? ParameterInfo::kCanAutomate : 0) | (info.stepCount > 0 && id != kl::P_TUNE ? ParameterInfo::kIsList : 0);
      auto* k = new Knob(info, this);
      k->setNormalized(val_[id].load());
      parameters.addParameter(k);
    }
    {
      std::lock_guard<std::mutex> g(wakeLock_);
      quit_ = false;
    }
    builder_ = std::thread([this] { builderLoop(); });
    return kResultOk;
  }
  tresult PLUGIN_API terminate() override {
    if (builder_.joinable()) {
      { std::lock_guard<std::mutex> g(wakeLock_); quit_ = true; wakeFlag_ = true; }
      wake_.notify_all();
      builder_.join();
    }
    {
      std::lock_guard<std::mutex> g(engineLock_);
      engine_.collect();
    }
    return SingleComponentEffect::terminate();
  }

  tresult PLUGIN_API setBusArrangements(SpeakerArrangement* inputs, int32 numIns, SpeakerArrangement* outputs, int32 numOuts) override {
    if (numIns == 0 && numOuts == 1 && outputs[0] == SpeakerArr::kStereo) return SingleComponentEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    return kResultFalse;
  }
  tresult PLUGIN_API canProcessSampleSize(int32 s) override { return s == kSample32 ? kResultTrue : kResultFalse; }
  tresult PLUGIN_API setupProcessing(ProcessSetup& setup) override {
    if (setup.symbolicSampleSize != kSample32 || setup.sampleRate <= 0) return kResultFalse;
    sr_.store(setup.sampleRate);
    return SingleComponentEffect::setupProcessing(setup);
  }
  tresult PLUGIN_API setActive(TBool state) override {
    std::lock_guard<std::mutex> g(engineLock_);   // (the host does not call process meanwhile)
    if (state) {
      engine_.collect();
      const double sr = rate();
      if (sr != engine_.sampleRate()) builtSr_ = 0;   // the program is built again for this rate
      engine_.prepare(sr, 512);
      buildIfNeeded(true);                            // ready for the first block
      gain_ = kl::volumeGain(val_[kl::P_VOLUME].load());
      gainCoef_ = (float)(1 - std::exp(-1 / (0.02 * sr)));
      fresh_ = true;   // a Volume the host sends with the first block is taken at once: nothing has sounded yet
      heldN_ = 0; lateN_ = 0; waitingSince_ = -1; gaveUpOn_ = -1; now_ = 0;
      std::fill(std::begin(lag_), std::end(lag_), (int64_t)0);
    } else {
      engine_.allSoundOff();
      sustain_ = false;
    }
    return SingleComponentEffect::setActive(state);
  }
  tresult PLUGIN_API setProcessing(TBool) override { return kResultOk; }
  uint32 PLUGIN_API getLatencySamples() override { return (uint32)engine_.latency(); }   // the master limiter's look-ahead
  uint32 PLUGIN_API getTailSamples() override { return (uint32)std::lround(8.0 * rate()); }   // echoes and spaces ring on

  // ------------------------------------------------------------------------------------------ audio
  tresult PLUGIN_API process(ProcessData& d) override {
    const kl::Library& L = library();
    // 1. knob moves since the last block: the last value of each (the engine reads its knobs once per block); the
    //    sustain pedal keeps every change, at its place in the block
    if (IParameterChanges* pc = d.inputParameterChanges) {
      const int32 n = pc->getParameterCount();
      for (int32 i = 0; i < n; i++) {
        IParamValueQueue* q = pc->getParameterData(i);
        if (!q) continue;
        const ParamID id = q->getParameterId();
        const int32 pts = q->getPointCount();
        if (pts <= 0 || id >= (ParamID)kl::NUM_PARAMS) continue;
        int32 off = 0; ParamValue v = 0;
        if (id == kl::P_SUSTAIN) {
          for (int32 k = 0; k < pts; k++)
            if (q->getPoint(k, off, v) == kResultOk) {
              const bool down = v >= 0.5;
              if (down != sustain_) { sustain_ = down; engine_.sustain(down, std::max(0, std::min(off, std::max(0, d.numSamples - 1)))); }
              val_[id].store(v);
            }
          continue;
        }
        if (q->getPoint(pts - 1, off, v) != kResultOk) continue;
        val_[id].store(v);
        if (id == kl::P_CATEGORY || id == kl::P_PRESET || (id >= (ParamID)kl::FIRST_TWEAK && id <= (ParamID)kl::LAST_TWEAK)) dirty_.store(true);
      }
    }
    // 2. offline (a bounce, a freeze): the host waits, so a new program is built here rather than on the builder thread
    if (processSetup.processMode == kOffline && dirty_.load()) {
      std::lock_guard<std::mutex> g(engineLock_);
      buildIfNeeded();
      engine_.collect();
    }
    // 3. notes. While the preset the knobs ask for is not staged yet, new notes wait for it (with their note-offs);
    //    once it is, they go out at the start of the block, keeping their spacing
    const int pi = L.at(val_[kl::P_CATEGORY].load(), val_[kl::P_PRESET].load());
    bool waiting = false;
    if (pi >= 0 && pi != ready_.load(std::memory_order_acquire) && pi != gaveUpOn_) {
      if (waitingSince_ < 0) waitingSince_ = now_;
      if ((double)(now_ - waitingSince_) < 0.25 * processSetup.sampleRate) waiting = true;
      else gaveUpOn_ = pi;   // (a build that failed or takes too long: play on with the program there is)
    }
    const int last = std::max(0, (int)d.numSamples - 1);
    if (!waiting) {
      waitingSince_ = -1;
      if (heldN_ > 0) {
        const int64_t base = held_[0].at;
        for (int i = 0; i < heldN_; i++) {
          const int off = (int)std::min<int64_t>(last, held_[i].at - base);
          const int k = held_[i].key;
          if (held_[i].on) { cancelLateOff(k, off); engine_.noteOn(k, held_[i].vel, off); lag_[k] = now_ + off - held_[i].at; }
          else { engine_.noteOff(k, off); lag_[k] = 0; }
        }
        heldN_ = 0;
      }
    }
    if (IEventList* ev = d.inputEvents) {
      const int32 n = ev->getEventCount();
      for (int32 i = 0; i < n; i++) {
        Event e{};
        if (ev->getEvent(i, e) != kResultOk) continue;
        const int off = std::max(0, std::min((int)e.sampleOffset, last));
        bool on = false; int key = -1; float vel = 0;
        if (e.type == Event::kNoteOnEvent) { key = e.noteOn.pitch; vel = e.noteOn.velocity; on = vel > 0; }
        else if (e.type == Event::kNoteOffEvent) key = e.noteOff.pitch;
        if (key < 0 || key > 127) continue;
        if (waiting && heldN_ < kMaxHeld) {
          bool hold = on;
          if (!on) for (int k = 0; k < heldN_ && !hold; k++) hold = held_[k].on && held_[k].key == key;   // the off of a waiting note
          if (hold) { held_[heldN_++] = Held{now_ + off, key, vel, on}; continue; }
        }
        if (on) { cancelLateOff(key, off); engine_.noteOn(key, vel, off); lag_[key] = 0; }
        else if (lag_[key] > 0 && lateN_ < kMaxHeld) { late_[lateN_++] = Late{now_ + off + lag_[key], key}; lag_[key] = 0; }   // a note that waited: its off waits as long
        else engine_.noteOff(key, off);
      }
    }
    for (int i = 0; i < lateN_;) {   // note-offs whose time has come
      if (late_[i].at < now_ + d.numSamples) { engine_.noteOff(late_[i].key, (int)std::max<int64_t>(0, late_[i].at - now_)); late_[i] = late_[--lateN_]; }
      else i++;
    }
    // 4. the host's tempo: synced echoes, LFOs and patterns follow it
    if (d.processContext && (d.processContext->state & ProcessContext::kTempoValid) && d.processContext->tempo > 0) engine_.setTempo(d.processContext->tempo);
    // 5. the macros (each from the preset's own position), the wheel, the bend, the pressure
    if (pi >= 0)
      for (int m = 0; m < kr::NUM_MACROS; m++) engine_.setMacro(m, kl::macroValue(val_[kl::P_MACRO1 + m].load(), L.all[(size_t)pi].home[m]));
    engine_.modWheel(val_[kl::P_WHEEL].load());
    engine_.pitchBend(2 * val_[kl::P_BEND].load() - 1);
    engine_.aftertouch(val_[kl::P_PRESSURE].load());
    // 6. the sound
    if (d.numSamples > 0) now_ += d.numSamples;
    if (d.numSamples <= 0 || d.numOutputs < 1 || !d.outputs[0].channelBuffers32 || d.outputs[0].numChannels < 2) return kResultOk;
    float* Lc = d.outputs[0].channelBuffers32[0];
    float* Rc = d.outputs[0].channelBuffers32[1];
    engine_.process(Lc, Rc, d.numSamples);
    const float target = kl::volumeGain(val_[kl::P_VOLUME].load());
    if (fresh_) { gain_ = target; fresh_ = false; }
    if (gain_ != target || target != 1.0f) {
      for (int32 i = 0; i < d.numSamples; i++) {
        gain_ += (target - gain_) * gainCoef_;
        if (std::fabs(target - gain_) < 1e-6f) gain_ = target;
        Lc[i] *= gain_; Rc[i] *= gain_;
      }
    }
    for (int32 i = 0; i < d.numSamples; i++) { Lc[i] = kl::safety(Lc[i]); Rc[i] = kl::safety(Rc[i]); }
    d.outputs[0].silenceFlags = 0;
    return kResultOk;
  }

  // ------------------------------------------------------------------------------------------ state
  // magic, layout version, the number of knobs, every knob's normalized value, then the preset's file name (which
  // wins over the Category and Preset values, so a project keeps its sound if a later library orders them otherwise)
  tresult PLUGIN_API getState(IBStream* state) override {
    if (!state) return kResultFalse;
    IBStreamer s(state, kLittleEndian);
    s.writeInt32u(kStateMagic); s.writeInt32u(kStateVersion); s.writeInt32u((uint32)kl::NUM_PARAMS);
    for (int i = 0; i < kl::NUM_PARAMS; i++) s.writeDouble(val_[i].load());
    const kl::Library& L = library();
    const int pi = L.at(val_[kl::P_CATEGORY].load(), val_[kl::P_PRESET].load());
    const std::string file = pi >= 0 ? L.all[(size_t)pi].file : std::string();
    s.writeInt32u((uint32)file.size());
    if (!file.empty()) s.writeRaw(file.data(), (TSize)file.size());
    return kResultOk;
  }
  // as the component and as the controller (one object here): the same state, read the same way
  tresult PLUGIN_API setState(IBStream* state) override { return loadState(state); }
  tresult PLUGIN_API setComponentState(IBStream* state) override { return loadState(state); }

  // ------------------------------------------------------------------------------------------ MIDI controllers
  // the mod wheel turns the Wheel knob; pitch bend, the sustain pedal and channel pressure have knobs on the last page
  tresult PLUGIN_API getMidiControllerAssignment(int32 busIndex, int16, CtrlNumber cc, ParamID& id) override {
    if (busIndex != 0) return kResultFalse;
    switch (cc) {
      case kCtrlModWheel: id = kl::P_WHEEL; return kResultTrue;
      case kPitchBend: id = kl::P_BEND; return kResultTrue;
      case kCtrlSustainOnOff: id = kl::P_SUSTAIN; return kResultTrue;
      case kAfterTouch: id = kl::P_PRESSURE; return kResultTrue;
      default: return midicc::find(parameters, busIndex, cc, id);   // the other knobs, by their place: see midi_cc.h
    }
  }

  // the value a knob shows in the host (the UI side's values: what the host shows the user)
  double shown(int id) const { const Parameter* p = const_cast<Plugin*>(this)->parameters.getParameter((ParamID)id); return p ? p->getNormalized() : 0; }

  OBJ_METHODS(Plugin, SingleComponentEffect)
  DEFINE_INTERFACES
    DEF_INTERFACE(IMidiMapping)
  END_DEFINE_INTERFACES(SingleComponentEffect)
  REFCOUNT_METHODS(SingleComponentEffect)

 private:
  double rate() const { const double s = sr_.load(); return s > 0 ? s : 48000; }

  tresult loadState(IBStream* state) {
    if (!state) return kResultFalse;
    IBStreamer s(state, kLittleEndian);
    uint32 magic = 0, version = 0, count = 0;
    if (!s.readInt32u(magic) || magic != kStateMagic || !s.readInt32u(version) || version != kStateVersion || !s.readInt32u(count)) return kResultFalse;
    double v[kl::NUM_PARAMS];
    for (int i = 0; i < kl::NUM_PARAMS; i++) v[i] = val_[i].load();
    for (uint32 i = 0; i < count; i++) {
      double x = 0;
      if (!s.readDouble(x)) return kResultFalse;
      if (i < (uint32)kl::NUM_PARAMS && x >= 0 && x <= 1) v[i] = x;
    }
    uint32 len = 0; std::string file;
    if (s.readInt32u(len) && len > 0 && len < 4096) {
      file.resize(len);
      if (s.readRaw(&file[0], (TSize)len) != (TSize)len) file.clear();
    }
    const kl::Library& L = library();
    const int fi = file.empty() ? -1 : L.find(file);
    if (fi >= 0) L.knobsFor(fi, v[kl::P_CATEGORY], v[kl::P_PRESET]);
    for (int i = 0; i < kl::NUM_PARAMS; i++) {
      val_[i].store(v[i]);
      if (Parameter* p = parameters.getParameter((ParamID)i)) p->setNormalized(v[i]);
    }
    dirty_.store(true);
    { std::lock_guard<std::mutex> g(wakeLock_); wakeFlag_ = true; }
    wake_.notify_all();
    return kResultOk;
  }

  // the builder thread: every 5 ms (or when woken) it builds and stages the program the knobs ask for; the audio
  // thread never waits for it and never wakes it (no lock, no system call there)
  void builderLoop() {
    std::unique_lock<std::mutex> lk(wakeLock_);
    while (!quit_) {
      lk.unlock();
      {
        std::lock_guard<std::mutex> g(engineLock_);
        buildIfNeeded();
        engine_.collect();
      }
      lk.lock();
      wake_.wait_for(lk, std::chrono::milliseconds(5), [this] { return quit_ || wakeFlag_; });
      wakeFlag_ = false;
    }
  }
  // with engineLock_ held: build and stage a program if the preset, the knobs or the rate changed since the last one
  bool buildIfNeeded(bool force = false) {
    if (!dirty_.exchange(false) && !force && built_ && builtSr_ == rate()) return false;
    const kl::Library& L = library();
    const double sr = rate();
    double n[kl::NUM_PARAMS];
    for (int i = 0; i < kl::NUM_PARAMS; i++) n[i] = val_[i].load();
    const int pi = L.at(n[kl::P_CATEGORY], n[kl::P_PRESET]);
    if (pi < 0) return false;
    const double* tw = n + kl::FIRST_TWEAK;
    if (built_ && pi == builtPreset_ && sr == builtSr_ && std::equal(tw, tw + kl::NUM_TWEAKS, builtTweaks_)) { ready_.store(pi, std::memory_order_release); return false; }
    const bool sameSound = built_ && pi == builtPreset_ && sr == builtSr_;
    if (!sameSound || identity_ == 0) identity_ = kr::nextIdentity();   // a new sound: the notes still ringing keep the old one
    kr::ProgramPtr prog;
    try { prog = kr::buildProgram(kl::applyTweaks(L.all[(size_t)pi].patch, n), sr, identity_, sameSound ? built_.get() : nullptr); } catch (...) { prog = nullptr; }
    builtPreset_ = pi; builtSr_ = sr; std::copy(tw, tw + kl::NUM_TWEAKS, builtTweaks_);
    if (!prog) return false;   // (a failed build is not tried again until something changes)
    engine_.stage(prog);
    built_ = prog;
    ready_.store(pi, std::memory_order_release);   // the engine takes it in at the start of its next block
    return true;
  }

  // the knobs as the audio thread last saw them (normalized), read by the builder
  std::atomic<double> val_[kl::NUM_PARAMS];
  std::atomic<bool> dirty_{true};
  std::atomic<double> sr_{0};

  // the engine: the builder, setActive and offline blocks take engineLock_ to prepare, stage and collect
  std::mutex engineLock_;
  kr::Engine engine_;
  kr::ProgramPtr built_;
  int builtPreset_ = -1;
  double builtSr_ = 0, builtTweaks_[kl::NUM_TWEAKS] = {};
  uint64_t identity_ = 0;

  std::thread builder_;
  std::mutex wakeLock_;
  std::condition_variable wake_;
  bool quit_ = true, wakeFlag_ = false;

  // audio thread only
  float gain_ = 1.0f, gainCoef_ = 0.001f;
  bool fresh_ = true;
  // notes waiting for a preset that is being built (the audio thread's own)
  struct Held { int64_t at; int key; float vel; bool on; };
  struct Late { int64_t at; int key; };
  static constexpr int kMaxHeld = 256;
  Held held_[kMaxHeld];
  Late late_[kMaxHeld];          // the note-offs of notes that waited, as late as their notes were
  int64_t lag_[128] = {};        // how late each key's sounding note started (0: on time)
  int heldN_ = 0, lateN_ = 0, gaveUpOn_ = -1;
  // a new note on a key whose late note-off is still to come: that off goes out now, before the new note
  void cancelLateOff(int key, int off) {
    for (int i = 0; i < lateN_;) if (late_[i].key == key) { engine_.noteOff(key, off); late_[i] = late_[--lateN_]; } else i++;
  }
  int64_t waitingSince_ = -1, now_ = 0;
  std::atomic<int> ready_{-1};   // the preset last staged (the builder's, read by the audio thread)
  bool sustain_ = false;
};

void Knob::toString(ParamValue v, String128 out) const {
  const kl::Library& L = library();
  const int id = (int)getInfo().id;
  const double cat = owner_->shown(kl::P_CATEGORY);
  const int preset = L.at(cat, id == kl::P_PRESET ? v : owner_->shown(kl::P_PRESET));
  copy16(out, kl::valueText(L, id, v, preset));
}
bool Knob::fromString(const TChar* s, ParamValue& v) const {
  if (!s) return false;
  std::string t;
  for (; *s && t.size() < 200; s++) t += (char)(*s < 128 ? *s : '?');
  const kl::Library& L = library();
  const double cat = owner_->shown(kl::P_CATEGORY);
  double n = 0;
  if (!kl::parseText(L, (int)getInfo().id, t, cat, L.at(cat, owner_->shown(kl::P_PRESET)), n)) return false;
  v = n;
  return true;
}

}  // namespace kroes_vst3

BEGIN_FACTORY_DEF("MrJeroen", "", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(kroes_vst3::kClassId), PClassInfo::kManyInstances, kVstAudioEffectClass, "KROES - Synth", 0, "Instrument|Synth", KROES_VERSION,
           kVstVersionString, kroes_vst3::Plugin::createInstance)
END_FACTORY
