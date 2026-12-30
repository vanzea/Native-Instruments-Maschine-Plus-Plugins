// KROES for Linux - the test host. Loads KROES.vst3 the way a host does (dlopen, ModuleEntry, the factory, one
// component that is also its controller), plays it offline or paced like a real-time host, and checks it against the
// KROES engine played directly with the same preset and knobs (kroes_layout.h's applyTweaks and macroValue).
// Built with the same compiler and flags as the plug-in, so the two can agree to the last bit.
//
//   kroes_host info     <bundle> <library.json>
//   kroes_host presets  <bundle> <library.json> [first] [count]   every preset vs the engine; CPU
//   kroes_host macros   <bundle> <library.json> [step]            macro knobs halfway and fully up vs the engine's macros
//   kroes_host tweaks   <bundle> <library.json>                   pages 2 and 3 at both ends vs the engine
//   kroes_host safety   <bundle> <library.json> [first] [count]   every preset with its knobs at random and at the ends
//   kroes_host state    <bundle> <library.json>                   save, restore in a new instance, restore by file name
//   kroes_host live     <bundle> <library.json>                   a preset change while playing, paced in real time
//   kroes_host blocks   <bundle> <library.json>                   the same phrase in different host block sizes
//   kroes_host rates    <bundle> <library.json>                   44.1, 48 and 96 kHz
//   kroes_host threads  <bundle> <library.json>                   four instances at once
//   kroes_host cpu      <bundle> <library.json> [voices]          every preset under a held chord; the heaviest
//   kroes_host unload   <bundle> [cycles]                         load, play, unload, again
//   kroes_host render   <bundle> <library.json> <file> <out.wav> [id=value ...]
#include <dlfcn.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstevents.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#undef RELEASE
#include "kroes_layout.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

static std::string readFile(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream ss; ss << f.rdbuf(); return ss.str(); }
static std::string str8(const char16* s) { std::string o; for (; *s; s++) o += (char)(*s < 128 ? *s : '?'); return o; }

// ------------------------------------------------------------------------------------------------ the host side
class HostApp : public IHostApplication {
 public:
  tresult PLUGIN_API getName(String128 name) override { const char* n = "KROES test host"; int i = 0; for (; n[i]; i++) name[i] = n[i]; name[i] = 0; return kResultOk; }
  tresult PLUGIN_API createInstance(TUID, TUID, void** obj) override { *obj = nullptr; return kResultFalse; }
  tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
    if (FUnknownPrivate::iidEqual(iid, IHostApplication::iid) || FUnknownPrivate::iidEqual(iid, FUnknown::iid)) { *obj = this; return kResultOk; }
    *obj = nullptr; return kNoInterface;
  }
  uint32 PLUGIN_API addRef() override { return 1; }
  uint32 PLUGIN_API release() override { return 1; }
};
static HostApp gHost;

struct Module {
  void* h = nullptr; IPluginFactory* f = nullptr; TUID cid{};
  bool load(const std::string& bundle) {
    const std::string so = bundle + "/Contents/x86_64-linux/KROES.so";
    h = dlopen(so.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) { std::printf("dlopen failed: %s\n", dlerror()); return false; }
    auto entry = (bool (*)(void*))dlsym(h, "ModuleEntry");
    if (!entry || !entry(h)) { std::printf("ModuleEntry failed\n"); return false; }
    auto gpf = (IPluginFactory* (*)())dlsym(h, "GetPluginFactory");
    f = gpf ? gpf() : nullptr;
    if (!f) return false;
    PClassInfo ci;
    for (int32 i = 0; i < f->countClasses(); i++) if (f->getClassInfo(i, &ci) == kResultOk && std::strcmp(ci.category, kVstAudioEffectClass) == 0) { std::memcpy(cid, ci.cid, sizeof(TUID)); return true; }
    return false;
  }
  void unload() {
    if (f) f->release();
    f = nullptr;
    if (h) { auto ex = (bool (*)())dlsym(h, "ModuleExit"); if (ex) ex(); dlclose(h); }
    h = nullptr;
  }
};

struct Inst {
  IComponent* comp = nullptr; IAudioProcessor* proc = nullptr; IEditController* ctrl = nullptr;
  ParameterChanges pc{64}; EventList ev{512}; ProcessContext ctx{};
  double sr = 48000; int maxBlock = 256; bool offline = true; int64 pos = 0; double tempo = 124;
  bool create(Module& m) {
    if (m.f->createInstance(m.cid, IComponent::iid, (void**)&comp) != kResultOk || !comp) return false;
    if (comp->initialize(&gHost) != kResultOk) return false;
    comp->queryInterface(IAudioProcessor::iid, (void**)&proc);
    comp->queryInterface(IEditController::iid, (void**)&ctrl);   // (one object: not initialized a second time)
    return proc && ctrl;
  }
  bool start(double rate = 48000, int block = 256, bool off = true) {
    sr = rate; maxBlock = block; offline = off;
    SpeakerArrangement out = SpeakerArr::kStereo;
    if (proc->setBusArrangements(nullptr, 0, &out, 1) != kResultOk) return false;
    comp->activateBus(kAudio, kOutput, 0, true); comp->activateBus(kEvent, kInput, 0, true);
    ProcessSetup s{off ? kOffline : kRealtime, kSample32, block, rate};
    if (proc->setupProcessing(s) != kResultOk) return false;
    if (comp->setActive(true) != kResultOk) return false;
    proc->setProcessing(true);
    return true;
  }
  void set(ParamID id, double v, int32 at = 0) {
    int32 qi = 0, pi = 0;
    if (IParamValueQueue* q = pc.addParameterData(id, qi)) q->addPoint(at, v, pi);
    ctrl->setParamNormalized(id, v);
  }
  void note(int at, bool on, int key, float vel) {
    Event e{}; e.busIndex = 0; e.sampleOffset = at;
    if (on) { e.type = Event::kNoteOnEvent; e.noteOn.channel = 0; e.noteOn.pitch = (int16)key; e.noteOn.velocity = vel; e.noteOn.noteId = -1; }
    else { e.type = Event::kNoteOffEvent; e.noteOff.channel = 0; e.noteOff.pitch = (int16)key; e.noteOff.velocity = 0; e.noteOff.noteId = -1; }
    ev.addEvent(e);
  }
  void process(float* L, float* R, int n) {
    ProcessData d{}; d.processMode = offline ? kOffline : kRealtime; d.symbolicSampleSize = kSample32; d.numSamples = n;
    AudioBusBuffers out{}; float* ch[2] = {L, R}; out.numChannels = 2; out.channelBuffers32 = ch;
    d.numOutputs = 1; d.outputs = &out; d.inputParameterChanges = &pc; d.inputEvents = &ev;
    ctx = ProcessContext{}; ctx.state = ProcessContext::kTempoValid | ProcessContext::kPlaying; ctx.tempo = tempo; ctx.sampleRate = sr; ctx.projectTimeSamples = pos;
    d.processContext = &ctx;
    proc->process(d);
    pc.clearQueue(); ev.clear(); pos += n;
  }
  std::string text(ParamID id) { String128 s{}; ctrl->getParamStringByValue(id, ctrl->getParamNormalized(id), s); return str8(s); }
  void stop() {
    proc->setProcessing(false); comp->setActive(false); comp->terminate();
    ctrl->release(); proc->release(); comp->release(); comp = nullptr; proc = nullptr; ctrl = nullptr;
  }
};

// a state in the plug-in's format (kroes_vst3.cpp: magic, layout version, count, the knobs, the preset's file name),
// restored before the instance is switched on, as a host opening a project does
static bool prime(Inst& I, const std::vector<double>& n, const std::string& file) {
  MemoryStream st; int32 w = 0;
  auto u32 = [&](uint32_t v) { st.write(&v, 4, &w); };
  u32(0x4B524F53); u32(1); u32((uint32_t)n.size());
  for (double v : n) st.write(&v, 8, &w);
  u32((uint32_t)file.size()); if (!file.empty()) st.write((void*)file.data(), (int32)file.size(), &w);
  st.seek(0, IBStream::kIBSeekSet, nullptr);
  if (I.comp->setState(&st) != kResultOk) return false;
  st.seek(0, IBStream::kIBSeekSet, nullptr); I.ctrl->setComponentState(&st);
  return true;
}

// ------------------------------------------------------------------------------------------------ phrases and renders
struct Note { double t, d; int key; double vel; };
struct Phrase { std::vector<Note> notes; double secs = 3; };
// a phrase that suits the category (as the KROES preset check plays them)
static Phrase phraseFor(const std::string& cat) {
  Phrase p;
  if (cat == "Kick" || cat == "Drums" || cat == "Percussion") { for (int i = 0; i < 4; i++) p.notes.push_back({0.05 + 0.5 * i, 0.08, cat == "Kick" ? 36 : cat == "Drums" ? 42 : 60 + 5 * i, 1.0 - 0.15 * i}); p.secs = 2.6; }
  else if (cat == "Kit") { const int k[] = {36, 42, 38, 46, 39, 37, 49, 51}; for (int i = 0; i < 8; i++) p.notes.push_back({0.05 + 0.25 * i, 0.08, k[i], 0.9}); p.secs = 3; }
  else if (cat == "Bass") { const int k[] = {36, 36, 39, 43, 36, 48}; for (int i = 0; i < 6; i++) p.notes.push_back({0.05 + 0.25 * i, 0.2, k[i], 0.85}); p.secs = 2.4; }
  else if (cat == "Keys" || cat == "Lead") { const int k[] = {60, 67, 63, 72}; for (int i = 0; i < 4; i++) p.notes.push_back({0.05 + 0.5 * i, 0.3, k[i], 0.85}); p.secs = 3.5; }
  else if (cat == "Bed" || cat == "Pad" || cat == "Strings" || cat == "Choir") { p.notes.push_back({0.05, 3.0, 48, 0.8}); p.secs = 5; }
  else { p.notes.push_back({0.05, 0.5, 60, 0.9}); p.notes.push_back({1.6, 0.5, 67, 0.7}); p.secs = 3.5; }
  return p;
}
struct Ev { int64_t at; bool on; int key; double vel; };
static std::vector<Ev> events(const Phrase& ph, double sr) {
  std::vector<Ev> e;
  for (const Note& n : ph.notes) { e.push_back({(int64_t)(n.t * sr), true, n.key, n.vel}); e.push_back({(int64_t)((n.t + n.d) * sr), false, n.key, 0}); }
  std::stable_sort(e.begin(), e.end(), [](const Ev& a, const Ev& b) { return a.at < b.at; });
  return e;
}
struct Audio { std::vector<float> L, R; double cpu = 0, rawPeak = 0; };   // rawPeak: the engine's, before the safety

// the knob values for a preset (Category and Preset pointing at it), the rest at their defaults
static std::vector<double> knobs(const kl::Library& lib, int preset) {
  std::vector<double> n(kl::NUM_PARAMS);
  for (int i = 0; i < kl::NUM_PARAMS; i++) n[(size_t)i] = lib.defaultNorm(i);
  lib.knobsFor(preset, n[kl::P_CATEGORY], n[kl::P_PRESET]);
  return n;
}
// through the plug-in: every knob set before the first block (offline, so the program is in place for sample 0)
static Audio viaPlugin(Inst& I, const std::vector<double>& n, const Phrase& ph, int block = 256) {
  Audio a; const int64_t frames = (int64_t)(ph.secs * I.sr); a.L.assign((size_t)frames, 0.f); a.R.assign((size_t)frames, 0.f);
  for (int i = 0; i < kl::NUM_PARAMS; i++) I.set((ParamID)i, n[(size_t)i]);
  const auto ev = events(ph, I.sr); size_t ei = 0;
  auto t0 = std::chrono::steady_clock::now();
  for (int64_t pos = 0; pos < frames; pos += block) {
    const int m = (int)std::min<int64_t>(block, frames - pos);
    while (ei < ev.size() && ev[ei].at < pos + m) { const Ev& v = ev[ei++]; I.note((int)std::max<int64_t>(0, v.at - pos), v.on, v.key, (float)v.vel); }
    I.process(a.L.data() + pos, a.R.data() + pos, m);
    if (pos == 0) t0 = std::chrono::steady_clock::now();   // (the first block builds the program: not counted)
  }
  a.cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * (double)frames / (double)std::max<int64_t>(1, frames - std::min<int64_t>(block, frames));
  return a;
}
// the engine on its own, with what the knobs mean (kroes_layout.h)
static Audio direct(const kl::Library& lib, const std::vector<double>& n, const Phrase& ph, double sr = 48000, int block = 256) {
  Audio a; const int64_t frames = (int64_t)(ph.secs * sr); a.L.assign((size_t)frames, 0.f); a.R.assign((size_t)frames, 0.f);
  const int pi = lib.at(n[kl::P_CATEGORY], n[kl::P_PRESET]);
  auto prog = kr::buildProgram(kl::applyTweaks(lib.all[(size_t)pi].patch, n.data()), sr);
  kr::Engine E(sr, 512); E.setTempo(124); E.stage(prog);
  for (int m = 0; m < kr::NUM_MACROS; m++) E.setMacro(m, kl::macroValue(n[(size_t)(kl::P_MACRO1 + m)], lib.all[(size_t)pi].home[m]));
  E.modWheel(n[kl::P_WHEEL]); E.pitchBend(2 * n[kl::P_BEND] - 1); E.aftertouch(n[kl::P_PRESSURE]);
  const float g = kl::volumeGain(n[kl::P_VOLUME]);
  const auto ev = events(ph, sr); size_t ei = 0;
  for (int64_t pos = 0; pos < frames; pos += block) {
    const int m = (int)std::min<int64_t>(block, frames - pos);
    while (ei < ev.size() && ev[ei].at < pos + m) { const Ev& v = ev[ei++]; const int off = (int)std::max<int64_t>(0, v.at - pos); if (v.on) E.noteOn(v.key, (float)v.vel, off); else E.noteOff(v.key, off); }
    E.process(a.L.data() + pos, a.R.data() + pos, m); E.collect();
    if (g != 1.0f) for (int i = 0; i < m; i++) { a.L[(size_t)(pos + i)] *= g; a.R[(size_t)(pos + i)] *= g; }
    for (int i = 0; i < m; i++) {
      float& l = a.L[(size_t)(pos + i)]; float& r = a.R[(size_t)(pos + i)];
      a.rawPeak = std::max(a.rawPeak, (double)std::max(std::fabs(l), std::fabs(r)));
      l = kl::safety(l); r = kl::safety(r);
    }
  }
  return a;
}
struct Stats { double peakDb, rmsDb; bool finite; };
static Stats stats(const Audio& a) {
  double pk = 0, ss = 0; bool fin = true;
  for (size_t i = 0; i < a.L.size(); i++) { const double l = a.L[i], r = a.R[i]; if (!std::isfinite(l) || !std::isfinite(r)) fin = false; else { pk = std::max(pk, std::max(std::fabs(l), std::fabs(r))); ss += l * l + r * r; } }
  return {20 * std::log10(pk + 1e-12), 10 * std::log10(ss / (2.0 * std::max<size_t>(1, a.L.size())) + 1e-20), fin};
}
static double maxDiff(const Audio& a, const Audio& b) {
  double m = 0;
  for (size_t i = 0; i < std::min(a.L.size(), b.L.size()); i++) m = std::max(m, std::max(std::fabs((double)a.L[i] - b.L[i]), std::fabs((double)a.R[i] - b.R[i])));
  return a.L.size() == b.L.size() ? m : 1e9;
}
static double rmsDiffDb(const Audio& a, const Audio& b) {   // the difference's level relative to a's
  double d = 0, s = 0;
  for (size_t i = 0; i < std::min(a.L.size(), b.L.size()); i++) { const double x = a.L[i] - b.L[i], y = a.R[i] - b.R[i]; d += x * x + y * y; s += (double)a.L[i] * a.L[i] + (double)a.R[i] * a.R[i]; }
  return 10 * std::log10((d + 1e-30) / (s + 1e-30));
}
static void writeWav(const std::string& path, const Audio& a, double sr) {
  std::ofstream f(path, std::ios::binary);
  auto u32 = [&](uint32_t v) { f.write((const char*)&v, 4); }; auto u16 = [&](uint16_t v) { f.write((const char*)&v, 2); };
  const uint32_t n = (uint32_t)a.L.size(), bytes = n * 2 * 2;
  f.write("RIFF", 4); u32(36 + bytes); f.write("WAVE", 4); f.write("fmt ", 4); u32(16); u16(1); u16(2); u32((uint32_t)sr); u32((uint32_t)sr * 4); u16(4); u16(16);
  f.write("data", 4); u32(bytes);
  for (uint32_t i = 0; i < n; i++) for (int c = 0; c < 2; c++) { const double x = std::max(-1.0, std::min(1.0, (double)(c ? a.R[i] : a.L[i]))); const int16_t q = (int16_t)std::lround(x * 32767); f.write((const char*)&q, 2); }
}

static int fail(const char* what) { std::printf("FAILED: %s\n", what); return 1; }

// ------------------------------------------------------------------------------------------------ the checks
static int cmdInfo(Module& M, const kl::Library* lib) {
  PFactoryInfo fi; M.f->getFactoryInfo(&fi);
  std::printf("factory: vendor \"%s\", %d class(es)\n", fi.vendor, M.f->countClasses());
  IPluginFactory2* f2 = nullptr;
  if (M.f->queryInterface(IPluginFactory2::iid, (void**)&f2) == kResultOk && f2) {
    for (int32 i = 0; i < f2->countClasses(); i++) { PClassInfo2 c; f2->getClassInfo2(i, &c); std::printf("  class \"%s\" %s, %s, version %s, sdk %s, vendor \"%s\"\n", c.name, c.category, c.subCategories, c.version, c.sdkVersion, c.vendor); }
    f2->release();
  }
  Inst I; if (!I.create(M) || !I.start()) return fail("create");
  BusInfo bi; I.comp->getBusInfo(kAudio, kOutput, 0, bi);
  std::printf("buses: %d audio in, %d audio out (\"%s\", %d channels), %d event in\n", I.comp->getBusCount(kAudio, kInput), I.comp->getBusCount(kAudio, kOutput), str8(bi.name).c_str(), bi.channelCount, I.comp->getBusCount(kEvent, kInput));
  std::printf("latency %u samples, tail %u samples (48 kHz)\n", I.proc->getLatencySamples(), I.proc->getTailSamples());
  const int32 n = I.ctrl->getParameterCount();
  std::printf("%d knobs:\n", n);
  for (int32 i = 0; i < n; i++) {
    ParameterInfo pi; I.ctrl->getParameterInfo(i, pi);
    if (i % 8 == 0) std::printf("  -- page %d\n", i / 8 + 1);
    std::printf("  %2u %-11s short \"%s\" steps %3d default %.4f \"%s\"%s%s\n", pi.id, str8(pi.title).c_str(), str8(pi.shortTitle).c_str(), pi.stepCount, pi.defaultNormalizedValue,
                I.text(pi.id).c_str(), (pi.flags & ParameterInfo::kCanAutomate) ? "" : " (not automatable)", (pi.flags & ParameterInfo::kIsList) ? " list" : "");
  }
  IMidiMapping* mm = nullptr;
  if (I.comp->queryInterface(IMidiMapping::iid, (void**)&mm) == kResultOk && mm) {
    std::printf("MIDI mapping:");
    for (int cc : {(int)kCtrlModWheel, (int)kPitchBend, (int)kCtrlSustainOnOff, (int)kAfterTouch, 7, 74}) { ParamID id = 0; if (mm->getMidiControllerAssignment(0, 0, (CtrlNumber)cc, id) == kResultTrue) std::printf(" cc%d->%u", cc, id); else std::printf(" cc%d->none", cc); }
    std::printf("\n"); mm->release();
  }
  // the text of a few values, as a host shows them while a knob turns
  auto show = [&](int id, std::initializer_list<double> vs) { std::printf("  %-10s", kl::def(id).title); for (double v : vs) { String128 s{}; I.ctrl->getParamStringByValue((ParamID)id, v, s); std::printf(" | %.2f: %s", v, str8(s).c_str()); } std::printf("\n"); };
  std::printf("value text:\n");
  show(kl::P_CATEGORY, {0, 0.5, 1}); show(kl::P_PRESET, {0, 0.05, 1}); show(kl::P_VOLUME, {0, 0.5, 0.8333, 1}); show(kl::P_TUNE, {0, 0.5, 0.75, 1});
  show(kl::P_ATTACK, {0, 0.25, 0.5, 1}); show(kl::P_CUTOFF, {0, 0.4, 0.5, 1}); show(kl::P_ECHOTIME, {0, 0.25, 0.5, 1}); show(kl::P_BEND, {0, 0.5, 1}); show(kl::P_SUSTAIN, {0, 1});
  // presets with named macros: what the macro knobs show at 0, halfway and fully up
  for (int c = 0, shown = 0; c < (int)lib->byCat.size() && shown < 4; c++) for (int pi : lib->byCat[(size_t)c]) if (lib->all[(size_t)pi].used[0]) {
    double cn = 0, pn = 0; lib->knobsFor(pi, cn, pn); I.set(kl::P_CATEGORY, cn); I.set(kl::P_PRESET, pn);
    float L[256], R[256]; I.process(L, R, 256);
    std::printf("  %-34s macros", ("\"" + I.text(kl::P_PRESET) + "\":").c_str());
    for (int m = 0; m < 4; m++) { std::printf(" ["); for (double v : {0.0, 0.5, 1.0}) { String128 s{}; I.ctrl->getParamStringByValue((ParamID)(kl::P_MACRO1 + m), v, s); std::printf("%s%s", v > 0 ? " | " : "", str8(s).c_str()); } std::printf("]"); }
    std::printf("\n"); shown++; break;
  }
  // typed values: the text of a value read back
  int ok = 0, tried = 0;
  for (int32 i = 0; i < n; i++) {
    ParameterInfo pi; I.ctrl->getParameterInfo(i, pi);
    for (double v : {0.0, 0.3, 0.5, 0.77, 1.0}) {
      if (pi.stepCount > 0) v = std::round(v * pi.stepCount) / pi.stepCount;
      String128 s{}; I.ctrl->getParamStringByValue(pi.id, v, s); ParamValue back = -1; tried++;
      String128 s2{};
      if (I.ctrl->getParamValueByString(pi.id, s, back) == kResultOk) { I.ctrl->getParamStringByValue(pi.id, back, s2); if (str8(s) == str8(s2)) ok++; else std::printf("  typed %s \"%s\" -> %.4f -> \"%s\"\n", kl::def((int)pi.id).title, str8(s).c_str(), back, str8(s2).c_str()); }
      else std::printf("  typed %s \"%s\": not read\n", kl::def((int)pi.id).title, str8(s).c_str());
    }
  }
  std::printf("typed values read back to the same text: %d of %d\n", ok, tried);
  I.stop();
  return 0;
}

static int cmdPresets(Module& M, const kl::Library& lib, int first, int count) {
  int bad = 0, same = 0, n = 0, touched = 0; double cpu = 0, audio = 0, worstDiff = 0, loudest = 0; std::string worstName;
  struct Slow { double x; std::string name; }; std::vector<Slow> slow;
  for (int pi = first; pi < (int)lib.all.size() && n < count; pi++, n++) {
    const kl::Preset& p = lib.all[(size_t)pi];
    const Phrase ph = phraseFor(p.category);
    const auto k = knobs(lib, pi);
    Inst I; if (!I.create(M) || !I.start()) return fail("create");
    const Audio a = viaPlugin(I, k, ph);
    const std::string shown = I.text(kl::P_PRESET);
    I.stop();
    const Audio b = direct(lib, k, ph);
    const Stats s = stats(a); const double d = maxDiff(a, b);
    cpu += a.cpu; audio += ph.secs; slow.push_back({a.cpu / ph.secs, p.name});
    if (b.rawPeak > kl::SAFE_KNEE) { touched++; std::printf("  touches the output safety as made: %s (engine peak %+.2f dBFS)\n", p.name.c_str(), 20 * std::log10(b.rawPeak)); }
    loudest = std::max(loudest, b.rawPeak);
    if (d == 0) same++;
    if (d > worstDiff) { worstDiff = d; worstName = p.name; }
    std::string problem;
    if (!s.finite) problem = "NOT FINITE"; else if (s.peakDb < -50) problem = "SILENT"; else if (s.peakDb > 0.01) problem = "OVER 0 dBFS";
    if (d > 1e-6) problem += (problem.empty() ? "" : ", ") + std::string("DIFFERS FROM THE ENGINE");
    if (shown != p.name) problem += (problem.empty() ? "" : ", ") + std::string("SHOWS \"") + shown + "\"";
    if (!problem.empty()) { bad++; std::printf("%-46s %-10s peak %6.1f rms %6.1f diff %.2g  %s\n", p.name.c_str(), p.category.c_str(), s.peakDb, s.rmsDb, d, problem.c_str()); }
  }
  std::sort(slow.begin(), slow.end(), [](const Slow& a, const Slow& b) { return a.x > b.x; });
  std::printf("%d presets: %d bit-identical to the engine played directly (largest difference %.2g, %s), %d with problems; loudest engine peak %+.2f dBFS, %d touch the output safety; plug-in CPU %.2f%% of one core on average at 48 kHz; slowest:",
              n, same, worstDiff, worstName.c_str(), bad, 20 * std::log10(loudest + 1e-12), touched, 100 * cpu / std::max(1e-9, audio));
  for (size_t i = 0; i < std::min<size_t>(5, slow.size()); i++) std::printf(" %s %.1f%%;", slow[i].name.c_str(), 100 * slow[i].x);
  std::printf("\n");
  return bad ? 1 : 0;
}

static int cmdMacros(Module& M, const kl::Library& lib, int step) {
  int bad = 0, n = 0, moved = 0;
  for (int pi = 0; pi < (int)lib.all.size(); pi += step) {
    const kl::Preset& p = lib.all[(size_t)pi];
    for (int m = 0; m < kr::NUM_MACROS; m++) {
      if (!p.used[m]) continue;
      const Phrase ph = phraseFor(p.category);
      const Audio mid = direct(lib, knobs(lib, pi), ph);
      for (double v : {0.5, 1.0}) {
        auto k = knobs(lib, pi); k[(size_t)(kl::P_MACRO1 + m)] = v;
        Inst I; if (!I.create(M) || !I.start()) return fail("create");
        const Audio a = viaPlugin(I, k, ph); I.stop();
        const Audio b = direct(lib, k, ph);
        const double d = maxDiff(a, b); n++;
        if (rmsDiffDb(mid, a) > -60) moved++; else if (v == 1.0) std::printf("  no audible change in this phrase: %s, macro %d \"%s\" fully up (%.0f dB)\n", p.name.c_str(), m + 1, p.macro[m].c_str(), rmsDiffDb(mid, a));
        if (d > 1e-6 || !stats(a).finite) { bad++; std::printf("%s macro %d at %.0f: differs from the engine (%.2g)\n", p.name.c_str(), m + 1, v, d); }
      }
    }
  }
  std::printf("%d macro settings (knob halfway and fully up) on every %dth preset: %d match the engine with that macro exactly, %d change the sound audibly against the preset as made (difference above -60 dB)\n", n, step, n - bad, moved);
  return bad ? 1 : 0;
}

static int cmdTweaks(Module& M, const kl::Library& lib) {
  // one preset of each category, every knob of pages 2 and 3 at both ends (and Tune at +12)
  int bad = 0, n = 0;
  std::vector<int> picks;
  for (const auto& c : lib.byCat) if (!c.empty()) picks.push_back(c[c.size() / 3]);
  std::printf("%-34s", "preset \\ knob at 0 / 1 (dB of change)");
  for (int id = kl::FIRST_TWEAK; id <= kl::LAST_TWEAK; id++) std::printf(" %9.9s", kl::def(id).title);
  std::printf("\n");
  for (int pi : picks) {
    const kl::Preset& p = lib.all[(size_t)pi];
    const Phrase ph = phraseFor(p.category);
    const Audio mid = direct(lib, knobs(lib, pi), ph);
    std::printf("%-34.34s", p.name.c_str());
    for (int id = kl::FIRST_TWEAK; id <= kl::LAST_TWEAK; id++) {
      std::string cell;
      for (double v : {0.0, 1.0}) {
        auto k = knobs(lib, pi);
        k[(size_t)id] = id == kl::P_TUNE && v == 1.0 ? kl::stepNorm(36, 48) : v;   // (Tune: -24 and +12)
        Inst I; if (!I.create(M) || !I.start()) return fail("create");
        const Audio a = viaPlugin(I, k, ph); I.stop();
        const Audio b = direct(lib, k, ph);
        const double d = maxDiff(a, b); const Stats s = stats(a); n++;
        if (d > 1e-6 || !s.finite || s.peakDb > 0.01) { bad++; std::printf("\n  %s %s=%.0f: diff %.2g finite %d peak %.1f\n", p.name.c_str(), kl::def(id).title, v, d, (int)s.finite, s.peakDb); }
        const double ch = rmsDiffDb(mid, a);
        char b2[16]; std::snprintf(b2, sizeof b2, "%s%d", cell.empty() ? "" : "/", ch < -90 ? -99 : (int)std::lround(ch)); cell += b2;
      }
      std::printf(" %9s", cell.c_str());
    }
    std::printf("\n");
  }
  std::printf("%d renders with a knob at an end: %d match the engine with the same change exactly and stay finite and under 0 dBFS (cells: the change against the preset as made, dB; -99 = no change)\n", n, n - bad);
  // Glide only acts between overlapping notes of a mono sound: a legato line on the first mono preset
  for (int pi = 0; pi < (int)lib.all.size(); pi++) {
    if ((int)lib.all[(size_t)pi].patch->get(kr::kp::PLAY_MODE) != kr::PM_MONO) continue;
    Phrase ph; const int keys[] = {48, 55, 51, 60}; for (int i = 0; i < 4; i++) ph.notes.push_back({0.05 + 0.4 * i, 0.5, keys[i], 0.85}); ph.secs = 2.6;
    const Audio mid = direct(lib, knobs(lib, pi), ph);
    std::printf("Glide on a legato line, %s:", lib.all[(size_t)pi].name.c_str());
    for (double v : {0.0, 0.75, 1.0}) {
      auto k = knobs(lib, pi); k[kl::P_GLIDE] = v;
      Inst I; if (!I.create(M) || !I.start()) return fail("create");
      const Audio a = viaPlugin(I, k, ph); I.stop();
      const double d = maxDiff(a, direct(lib, k, ph)); if (d > 1e-6) bad++;
      std::printf(" | knob %.2f (\"%s\"): change %d dB%s", v, kl::valueText(lib, kl::P_GLIDE, v, pi).c_str(), (int)std::lround(std::max(-99.0, rmsDiffDb(mid, a))), d > 1e-6 ? " DIFFERS FROM THE ENGINE" : "");
    }
    std::printf("\n");
    break;
  }
  return bad ? 1 : 0;
}

static int cmdSafety(Module& M, const kl::Library& lib, int first, int count) {
  std::mt19937 rng(1234); std::uniform_real_distribution<double> U(0, 1);
  int bad = 0, n = 0, silent = 0, soft = 0;
  for (int pi = first; pi < (int)lib.all.size() && pi < first + count; pi++) {
    const kl::Preset& p = lib.all[(size_t)pi];
    const Phrase ph = phraseFor(p.category);
    for (int t = 0; t < 4; t++) {
      auto k = knobs(lib, pi);
      for (int id = kl::P_MACRO1; id <= kl::P_WHEEL; id++) k[(size_t)id] = t == 0 ? 0 : t == 1 ? 1 : U(rng);
      for (int id = kl::FIRST_TWEAK; id <= kl::LAST_TWEAK; id++) k[(size_t)id] = t == 0 ? 0 : t == 1 ? 1 : U(rng);
      k[kl::P_TUNE] = t == 0 ? 0 : t == 1 ? 1 : kl::stepNorm((int)(U(rng) * 48), 48);
      k[kl::P_ECHOTIME] = kl::stepNorm((int)(U(rng) * 9) % 9, 8);
      k[kl::P_BEND] = U(rng); k[kl::P_PRESSURE] = U(rng);
      Inst I; if (!I.create(M) || !I.start()) return fail("create");
      const Audio a = viaPlugin(I, k, ph); I.stop();
      const Stats s = stats(a); n++;
      if (!s.finite || s.peakDb > 1e-6) { bad++; std::printf("%-46s setting %d: finite %d peak %.2f dBFS\n", p.name.c_str(), t, (int)s.finite, s.peakDb); }
      if (s.peakDb > -1.0) { soft++; if (soft <= 12) std::printf("  in the safety's knee: %-40s setting %d, peak %.2f dBFS\n", p.name.c_str(), t, s.peakDb); }
      if (s.peakDb < -60) silent++;
    }
  }
  std::printf("%d renders (presets %d..%d, knobs all at 0, all at 1, twice at random): %d not finite or over 0 dBFS; %d reach the output safety's knee (above -1 dBFS); %d near-silent (an attack or cutoff at an end can do that)\n", n, first, std::min((int)lib.all.size(), first + count) - 1, bad, soft, silent);
  return bad ? 1 : 0;
}

static int cmdState(Module& M, const kl::Library& lib) {
  int bad = 0;
  // a preset with macros, knobs off the middle
  int pi = -1; for (int i = 0; i < (int)lib.all.size(); i++) if (lib.all[(size_t)i].category == "Lead" && lib.all[(size_t)i].used[0]) { pi = i; break; }
  auto k = knobs(lib, pi);
  k[kl::P_MACRO1] = 0.8; k[kl::P_ATTACK] = 0.3; k[kl::P_CUTOFF] = 0.35; k[kl::P_ECHO] = 0.9; k[kl::P_ECHOTIME] = kl::stepNorm(3, 8); k[kl::P_VOLUME] = 0.7; k[kl::P_TUNE] = kl::stepNorm(29, 48);
  const Phrase ph = phraseFor(lib.all[(size_t)pi].category);
  MemoryStream st;
  Audio a;
  { Inst I; if (!I.create(M) || !I.start()) return fail("create"); a = viaPlugin(I, k, ph); if (I.comp->getState(&st) != kResultOk) return fail("getState"); I.stop(); }
  // restored into a fresh instance before it is switched on, as a host opening a project does
  Audio b;
  { Inst I; if (!I.create(M)) return fail("create"); st.seek(0, IBStream::kIBSeekSet, nullptr); if (I.comp->setState(&st) != kResultOk) return fail("setState");
    st.seek(0, IBStream::kIBSeekSet, nullptr); I.ctrl->setComponentState(&st);
    for (int i = 0; i < kl::NUM_PARAMS; i++) if (std::fabs(I.ctrl->getParamNormalized((ParamID)i) - k[(size_t)i]) > 1e-12) { bad++; std::printf("knob %d restored as %.6f, saved %.6f\n", i, I.ctrl->getParamNormalized((ParamID)i), k[(size_t)i]); }
    const std::string shown = I.text(kl::P_PRESET), m1 = I.text(kl::P_MACRO1);
    if (!I.start()) return fail("start");
    const int64_t frames = (int64_t)(ph.secs * I.sr); b.L.assign((size_t)frames, 0.f); b.R.assign((size_t)frames, 0.f);
    const auto ev = events(ph, I.sr); size_t ei = 0;
    for (int64_t pos = 0; pos < frames; pos += 256) { const int m = (int)std::min<int64_t>(256, frames - pos); while (ei < ev.size() && ev[ei].at < pos + m) { const Ev& v = ev[ei++]; I.note((int)std::max<int64_t>(0, v.at - pos), v.on, v.key, (float)v.vel); } I.process(b.L.data() + pos, b.R.data() + pos, m); }
    std::printf("restored: Preset shows \"%s\", Macro 1 \"%s\", Echo time \"%s\", Tune \"%s\", Volume \"%s\"\n", shown.c_str(), m1.c_str(), I.text(kl::P_ECHOTIME).c_str(), I.text(kl::P_TUNE).c_str(), I.text(kl::P_VOLUME).c_str());
    I.stop(); }
  const double d = maxDiff(a, b);
  std::printf("state of %lld bytes; the restored instance plays it %s (largest difference %.2g)\n", (long long)st.getSize(), d == 0 ? "identically" : "DIFFERENTLY", d);
  if (d != 0) bad++;
  // the file name wins over the Category/Preset values (a later library could order the presets otherwise)
  {
    std::vector<char> raw((size_t)st.getSize()); st.seek(0, IBStream::kIBSeekSet, nullptr); int32 got = 0; st.read(raw.data(), (int32)raw.size(), &got);
    double other = 0; std::memcpy(&other, raw.data() + 12 + 8 * kl::P_PRESET, 8); other = other > 0.5 ? 0 : 1; std::memcpy(raw.data() + 12 + 8 * kl::P_PRESET, &other, 8);
    MemoryStream st2; int32 w = 0; st2.write(raw.data(), (int32)raw.size(), &w); st2.seek(0, IBStream::kIBSeekSet, nullptr);
    Inst I; if (!I.create(M)) return fail("create"); I.comp->setState(&st2);
    const std::string shown = I.text(kl::P_PRESET);
    std::printf("a state whose Preset value points elsewhere but names %s: restored as \"%s\" %s\n", lib.all[(size_t)pi].file.c_str(), shown.c_str(), shown == lib.all[(size_t)pi].name ? "(right)" : "(WRONG)");
    if (shown != lib.all[(size_t)pi].name) bad++;
    I.stop();
  }
  // a state from something else is refused
  { MemoryStream junk; const char z[64] = "not a KROES state"; int32 w = 0; junk.write((void*)z, 64, &w); junk.seek(0, IBStream::kIBSeekSet, nullptr);
    Inst I; if (!I.create(M)) return fail("create"); const tresult r = I.comp->setState(&junk); std::printf("a foreign state: %s\n", r == kResultOk ? "ACCEPTED" : "refused"); if (r == kResultOk) bad++; I.stop(); }
  return bad ? 1 : 0;
}

static int cmdLive(Module& M, const kl::Library& lib) {
  // paced like a real-time host (one 256-frame block every 5.3 ms); the new program is built on the plug-in's own
  // thread, so the audio thread never waits for it
  const int BS = 256; const double SR = 48000;
  auto byName = [&](const char* n) { for (int i = 0; i < (int)lib.all.size(); i++) if (lib.all[(size_t)i].name == n) return i; return -1; };
  auto dry = [&](int i) { const auto& p = *lib.all[(size_t)i].patch; using namespace kr::kp; return p.get(OUT_ECHO) == 0 && p.get(OUT_SPACE) == 0 && p.get(OUT_SPRING) == 0; };
  struct Step { int block; int kind; int key; float vel; int preset; };   // kind 0 note on, 1 note off, 2 preset
  auto play = [&](Inst& I, int startPreset, const std::vector<Step>& steps, int blocks, bool paced) {
    Audio a; a.L.assign((size_t)blocks * BS, 0.f); a.R.assign((size_t)blocks * BS, 0.f);
    const auto k = knobs(lib, startPreset); for (int i = 0; i < kl::NUM_PARAMS; i++) I.set((ParamID)i, k[(size_t)i]);
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; b++) {
      for (const Step& s : steps) if (s.block == b) {
        if (s.kind == 0) I.note(0, true, s.key, s.vel); else if (s.kind == 1) I.note(0, false, s.key, 0);
        else { const auto k2 = knobs(lib, s.preset); I.set(kl::P_CATEGORY, k2[kl::P_CATEGORY]); I.set(kl::P_PRESET, k2[kl::P_PRESET]); }
      }
      I.process(a.L.data() + (size_t)b * BS, a.R.data() + (size_t)b * BS, BS);
      if (paced) std::this_thread::sleep_until(t0 + std::chrono::microseconds((int64_t)((b + 1) * BS * 1e6 / SR)));
    }
    return a;
  };
  auto rmsDb = [](const Audio& a, size_t from, size_t to) { double ss = 0; for (size_t i = from; i < to; i++) ss += (double)a.L[i] * a.L[i] + (double)a.R[i] * a.R[i]; return 10 * std::log10(ss / (2.0 * std::max<size_t>(1, to - from)) + 1e-20); };
  int bad = 0;
  // A. a pad held across a preset change: when does the new program take over, and what happens to the held note
  {
    const int pad = byName("GDT-1 chord pad"), next = byName("GDT-1 dub stab m7");
    const int blocks = (int)(3.0 * SR / BS), sw = (int)(1.0 * SR / BS);
    Inst I; if (!I.create(M) || !prime(I, knobs(lib, pad), lib.all[(size_t)pad].file) || !I.start(SR, BS, false)) return fail("create");
    const Audio a = play(I, pad, {{0, 0, 48, 0.8f, 0}, {sw, 2, 0, 0, next}}, blocks, true);
    const std::string shown = I.text(kl::P_PRESET); I.stop();
    Inst J; if (!J.create(M) || !prime(J, knobs(lib, pad), lib.all[(size_t)pad].file) || !J.start(SR, BS, true)) return fail("create");
    const Audio ref = play(J, pad, {{0, 0, 48, 0.8f, 0}}, blocks, false); J.stop();
    int took = -1; for (int b = sw; b < blocks && took < 0; b++) for (int i = 0; i < BS; i++) if (a.L[(size_t)b * BS + i] != ref.L[(size_t)b * BS + i]) { took = b; break; }
    const size_t w = (size_t)(0.1 * SR);
    const double before = took > 0 ? rmsDb(a, (size_t)took * BS - w, (size_t)took * BS) : 0, after = took > 0 ? rmsDb(a, (size_t)took * BS, (size_t)took * BS + w) : 0;
    const Stats s = stats(a);
    std::printf("A. \"%s\" held, preset changed at 1.000 s to \"%s\" (shows \"%s\"): the new program took over after %.1f ms; the held note rang on through it, %+.1f dB (the new preset's effects and output trim: %+.1f dB against %+.1f dB); finite %d, peak %.1f dBFS\n",
                lib.all[(size_t)pad].name.c_str(), lib.all[(size_t)next].name.c_str(), shown.c_str(), took < 0 ? -1.0 : (took - sw) * BS * 1000.0 / SR, after - before,
                lib.all[(size_t)next].patch->trim, lib.all[(size_t)pad].patch->trim, (int)s.finite, s.peakDb);
    if (took < 0 || (took - sw) * BS / SR > 0.25 || !s.finite || shown != lib.all[(size_t)next].name) bad++;
  }
  // B. notes after a change sound like the new preset: a dry keys sound, then a dry bass line 0.5 s after the change,
  //    against the bass preset played on its own (per-note randomness differs, so this compares levels, not samples)
  {
    int from = -1, to = -1;
    for (int i = 0; i < (int)lib.all.size(); i++) { if (from < 0 && lib.all[(size_t)i].category == "Keys" && dry(i)) from = i; if (to < 0 && lib.all[(size_t)i].category == "Bass" && dry(i)) to = i; }
    const int blocks = (int)(3.5 * SR / BS), sw = (int)(1.0 * SR / BS), go = (int)(1.5 * SR / BS);
    std::vector<Step> before = {{0, 0, 60, 0.9f, 0}, {20, 1, 60, 0, 0}, {40, 0, 64, 0.9f, 0}, {60, 1, 64, 0, 0}}, after;
    const int keys[] = {36, 36, 39, 43, 36, 48};
    for (int i = 0; i < 6; i++) { after.push_back({go + 47 * i, 0, keys[i], 0.85f, 0}); after.push_back({go + 47 * i + 37, 1, keys[i], 0, 0}); }
    std::vector<Step> live = before; live.push_back({sw, 2, 0, 0, to}); live.insert(live.end(), after.begin(), after.end());
    Inst I; if (!I.create(M) || !I.start(SR, BS, false)) return fail("create");
    const Audio a = play(I, from, live, blocks, true); I.stop();
    Inst J; if (!J.create(M) || !J.start(SR, BS, true)) return fail("create");
    const Audio ref = play(J, to, after, blocks, false); J.stop();
    const size_t s0 = (size_t)go * BS, s1 = a.L.size();
    const double la = rmsDb(a, s0, s1), lr = rmsDb(ref, s0, s1);
    std::printf("B. \"%s\", changed to \"%s\" at 1.0 s, a bass line from 1.5 s: %.1f dB RMS, the bass preset alone %.1f dB (difference %+.2f dB)\n",
                lib.all[(size_t)from].name.c_str(), lib.all[(size_t)to].name.c_str(), la, lr, la - lr);
    if (std::fabs(la - lr) > 1.0 || !stats(a).finite) bad++;
  }
  // D. a preset change and a note in the same block (a pattern that switches sound on a step): the note waits for
  //    the new preset and plays it, a few milliseconds late, for as long as it was held. Checked against the new
  //    preset played on its own with the note that many blocks later (some presets drift with time, so a note played
  //    later is a little different: the reference is shifted, not the render)
  {
    struct Case { const char* from; const char* to; };
    for (const Case& c : {Case{"Betonhart bass", "Acid squelch"}, Case{"Muted pluck", "Metal dense bed"}, Case{"Open Kick thump", "GDT-1 chord pad minor"}}) {
      const int from = byName(c.from), to = byName(c.to);
      if (from < 0 || to < 0) { std::printf("D. (no preset %s or %s)\n", c.from, c.to); bad++; continue; }
      const int blocks = (int)(2.0 * SR / BS), at = 40, len = 60;
      Inst I; if (!I.create(M) || !prime(I, knobs(lib, from), lib.all[(size_t)from].file) || !I.start(SR, BS, false)) return fail("create");
      const Audio a = play(I, from, {{at, 2, 0, 0, to}, {at, 0, 48, 0.9f, 0}, {at + len, 1, 48, 0, 0}}, blocks, true); I.stop();
      auto onset = [](const Audio& x) { for (size_t i = 0; i < x.L.size(); i++) if (std::fabs(x.L[i]) > 1e-4f || std::fabs(x.R[i]) > 1e-4f) return (long)i; return -1L; };
      auto alone = [&](int k) { Inst J; J.create(M); prime(J, knobs(lib, to), lib.all[(size_t)to].file); J.start(SR, BS, true); Audio r = play(J, to, {{at + k, 0, 48, 0.9f, 0}, {at + k + len, 1, 48, 0, 0}}, blocks, false); J.stop(); return r; };
      const long oa = onset(a), o0 = onset(alone(0));
      const int k0 = (int)std::lround((double)(oa - o0) / BS);
      int best = -1; double bestDb = 1e9;
      for (int k = std::max(0, k0 - 6); k <= k0 + 6; k++) { const double db = rmsDiffDb(alone(k), a); if (db < bestDb) { bestDb = db; best = k; } }
      std::printf("D. \"%s\" -> \"%s\" with a note in the same block: the note waited %d blocks (%.1f ms), then played the new preset for its full length (difference to the new preset played alone %d blocks later: %.0f dB)\n",
                  c.from, c.to, best, best * BS * 1000.0 / SR, best, bestDb);
      if (oa < 0 || best < 0 || best * BS > 0.25 * SR + BS || bestDb > -60) bad++;
    }
  }
  // C. turning knobs while playing: every knob of pages 1-3 swept through a held chord, a sweep each 40 ms
  {
    const int pi = byName("Polysynth pad");
    const int blocks = (int)(4.0 * SR / BS);
    Inst I; if (!I.create(M) || !I.start(SR, BS, false)) return fail("create");
    const auto k = knobs(lib, pi); for (int i = 0; i < kl::NUM_PARAMS; i++) I.set((ParamID)i, k[(size_t)i]);
    Audio a; a.L.assign((size_t)blocks * BS, 0.f); a.R.assign((size_t)blocks * BS, 0.f);
    std::mt19937 rng(7); std::uniform_real_distribution<double> U(0, 1);
    const auto t0 = std::chrono::steady_clock::now();
    for (int b = 0; b < blocks; b++) {
      if (b == 0) { I.note(0, true, 48, 0.8f); I.note(0, true, 55, 0.8f); I.note(0, true, 63, 0.8f); }
      if (b % 8 == 0 && b > 10) { const int id = 2 + (int)(U(rng) * (kl::LAST_TWEAK - 1)); if (id != kl::P_VOLUME) I.set((ParamID)id, U(rng), (int)(U(rng) * BS)); }
      I.process(a.L.data() + (size_t)b * BS, a.R.data() + (size_t)b * BS, BS);
      std::this_thread::sleep_until(t0 + std::chrono::microseconds((int64_t)((b + 1) * BS * 1e6 / SR)));
    }
    I.stop();
    const Stats s = stats(a);
    // the largest jump between neighbouring samples: a click would show here
    double jump = 0; for (size_t i = 1; i < a.L.size(); i++) jump = std::max(jump, (double)std::fabs(a.L[i] - a.L[i - 1]));
    std::printf("C. knobs turned at random every 43 ms while a chord is held (\"%s\", %d moves): finite %d, peak %.1f dBFS, largest step between samples %.3f\n",
                lib.all[(size_t)pi].name.c_str(), blocks / 8 - 1, (int)s.finite, s.peakDb, jump);
    if (!s.finite) bad++;
  }
  return bad ? 1 : 0;
}

static int cmdBlocks(Module& M, const kl::Library& lib) {
  int bad = 0;
  for (int pi : {lib.byCat[4][0], lib.byCat[7][3], lib.byCat[0][5], lib.byCat[3][0], lib.byCat[11][2]}) {
    const kl::Preset& p = lib.all[(size_t)pi]; const Phrase ph = phraseFor(p.category); const auto k = knobs(lib, pi);
    Audio ref; { Inst I; I.create(M); I.start(48000, 256); ref = viaPlugin(I, k, ph, 256); I.stop(); }
    std::printf("%-40s", p.name.c_str());
    for (int bs : {1, 37, 64, 500, 512, 1024, 4096}) {
      Audio a; { Inst I; I.create(M); I.start(48000, bs); a = viaPlugin(I, k, ph, bs); I.stop(); }
      const double d = maxDiff(ref, a);
      std::printf(" | %d: %s", bs, d == 0 ? "same" : (std::to_string((int)std::lround(20 * std::log10(d + 1e-30))) + " dB").c_str());
      if (d > 1e-4 || !stats(a).finite) bad++;
    }
    std::printf("\n");
  }
  std::printf("host block sizes against 256 frames: 'same' is bit-identical; otherwise the largest difference (dBFS)\n");
  return bad ? 1 : 0;
}

static int cmdRates(Module& M, const kl::Library& lib) {
  int bad = 0;
  for (double sr : {44100.0, 48000.0, 96000.0}) {
    for (int pi : {lib.byCat[4][0], lib.byCat[7][3], lib.byCat[3][0], lib.byCat[10][1]}) {
      const kl::Preset& p = lib.all[(size_t)pi]; const Phrase ph = phraseFor(p.category); const auto k = knobs(lib, pi);
      Inst I; I.create(M); if (!I.start(sr, 512)) return fail("start");
      const Audio a = viaPlugin(I, k, ph, 512); const uint32 lat = I.proc->getLatencySamples(); I.stop();
      const Audio b = direct(lib, k, ph, sr, 512);
      const Stats s = stats(a); const double d = maxDiff(a, b);
      std::printf("%6.0f Hz %-38s latency %3u, peak %6.1f, rms %6.1f, vs engine %s\n", sr, p.name.c_str(), lat, s.peakDb, s.rmsDb, d == 0 ? "identical" : "DIFFERENT");
      if (!s.finite || s.peakDb < -50 || d != 0 || lat != (uint32)std::lround(0.006 * sr)) bad++;
    }
  }
  return bad ? 1 : 0;
}

static int cmdThreads(Module& M, const kl::Library& lib) {
  std::vector<int> picks = {lib.byCat[4][2], lib.byCat[7][1], lib.byCat[3][1], lib.byCat[9][0]};
  std::vector<Audio> alone(4), together(4);
  for (int i = 0; i < 4; i++) { Inst I; I.create(M); I.start(); alone[(size_t)i] = viaPlugin(I, knobs(lib, picks[(size_t)i]), phraseFor(lib.all[(size_t)picks[(size_t)i]].category)); I.stop(); }
  std::vector<std::thread> ts;
  for (int i = 0; i < 4; i++) ts.emplace_back([&, i] { Inst I; I.create(M); I.start(); together[(size_t)i] = viaPlugin(I, knobs(lib, picks[(size_t)i]), phraseFor(lib.all[(size_t)picks[(size_t)i]].category)); I.stop(); });
  for (auto& t : ts) t.join();
  int bad = 0;
  for (int i = 0; i < 4; i++) { const double d = maxDiff(alone[(size_t)i], together[(size_t)i]); std::printf("%-40s four at once vs alone: %s\n", lib.all[(size_t)picks[(size_t)i]].name.c_str(), d == 0 ? "identical" : "DIFFERENT"); if (d != 0) bad++; }
  return bad ? 1 : 0;
}

// CPU under load: every preset with a held chord of `voices` notes (kits: a fast beat over all pieces), 3 s, the
// first block (the build) not counted; the heaviest listed
static int cmdCpu(Module& M, const kl::Library& lib, int voices) {
  struct Row { double pct; std::string name, cat; }; std::vector<Row> rows; double sum = 0;
  for (int pi = 0; pi < (int)lib.all.size(); pi++) {
    const kl::Preset& p = lib.all[(size_t)pi];
    Phrase ph; ph.secs = 3;
    if (p.category == "Kit" || p.category == "Drums" || p.category == "Kick" || p.category == "Percussion") {
      for (int i = 0; i < 24; i++) ph.notes.push_back({0.02 + 0.125 * i, 0.06, 36 + (i * 5) % 16, 0.9});
    } else {
      const int ch[8] = {48, 55, 60, 63, 67, 70, 72, 75};
      for (int v = 0; v < voices; v++) ph.notes.push_back({0.02 + 0.01 * v, 2.6, ch[v % 8] + 12 * (v / 8), 0.8});
    }
    Inst I; if (!I.create(M) || !I.start()) return fail("create");
    const Audio a = viaPlugin(I, knobs(lib, pi), ph); I.stop();
    rows.push_back({100 * a.cpu / ph.secs, p.name, p.category}); sum += 100 * a.cpu / ph.secs;
  }
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.pct > b.pct; });
  std::printf("CPU with %d-note chords (drums: a 1/16 beat), %% of one core at 48 kHz, block 256: average %.2f%%, median %.2f%%, heaviest:\n", voices, sum / rows.size(), rows[rows.size() / 2].pct);
  for (size_t i = 0; i < std::min<size_t>(12, rows.size()); i++) std::printf("  %5.1f%%  %-44s %s\n", rows[i].pct, rows[i].name.c_str(), rows[i].cat.c_str());
  return 0;
}

static int cmdUnload(const std::string& bundle, int cycles) {
  for (int c = 0; c < cycles; c++) {
    Module M; if (!M.load(bundle)) return fail("load");
    Inst I; if (!I.create(M) || !I.start()) return fail("create");
    float L[512], R[512]; I.set(kl::P_CATEGORY, kl::stepNorm(7, 11)); I.note(0, true, 60, 0.8f);
    for (int b = 0; b < 40; b++) I.process(L, R, 512);
    I.stop(); M.unload();
  }
  std::printf("%d cycles of load, play, unload: no crash; exiting now (a static destroyed after the unload would crash here)\n", cycles);
  return 0;
}

static int cmdRender(Module& M, const kl::Library& lib, const std::string& file, const std::string& out, int argc, char** argv, int at) {
  const int pi = lib.find(file); if (pi < 0) return fail("no such preset");
  auto k = knobs(lib, pi);
  for (int i = at; i < argc; i++) { int id; double v; if (std::sscanf(argv[i], "%d=%lf", &id, &v) == 2 && id >= 0 && id < kl::NUM_PARAMS) k[(size_t)id] = v; }
  const Phrase ph = phraseFor(lib.all[(size_t)pi].category);
  Inst I; I.create(M); I.start(); const Audio a = viaPlugin(I, k, ph); I.stop();
  writeWav(out, a, 48000); const Stats s = stats(a);
  std::printf("%s: peak %.1f dBFS, rms %.1f dB -> %s\n", lib.all[(size_t)pi].name.c_str(), s.peakDb, s.rmsDb, out.c_str());
  return 0;
}

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "usage: kroes_host <command> <bundle> [library.json] ...\n"); return 2; }
  const std::string cmd = argv[1], bundle = argv[2];
  if (cmd == "unload") return cmdUnload(bundle, argc > 3 ? std::atoi(argv[3]) : 20);
  Module M; if (!M.load(bundle)) return 1;
  int r = 0;
  if (argc < 4) { std::fprintf(stderr, "needs the library.json\n"); return 2; }
  const std::string js = readFile(argv[3]);
  const kl::Library lib = kl::Library::load(js.data(), js.size());
  {
    if (cmd == "info") r = cmdInfo(M, &lib);
    else if (cmd == "presets") r = cmdPresets(M, lib, argc > 4 ? std::atoi(argv[4]) : 0, argc > 5 ? std::atoi(argv[5]) : 100000);
    else if (cmd == "macros") r = cmdMacros(M, lib, argc > 4 ? std::atoi(argv[4]) : 1);
    else if (cmd == "tweaks") r = cmdTweaks(M, lib);
    else if (cmd == "safety") r = cmdSafety(M, lib, argc > 4 ? std::atoi(argv[4]) : 0, argc > 5 ? std::atoi(argv[5]) : 100000);
    else if (cmd == "state") r = cmdState(M, lib);
    else if (cmd == "live") r = cmdLive(M, lib);
    else if (cmd == "blocks") r = cmdBlocks(M, lib);
    else if (cmd == "rates") r = cmdRates(M, lib);
    else if (cmd == "threads") r = cmdThreads(M, lib);
    else if (cmd == "cpu") r = cmdCpu(M, lib, argc > 4 ? std::atoi(argv[4]) : 4);
    else if (cmd == "render" && argc > 5) r = cmdRender(M, lib, argv[4], argv[5], argc, argv, 6);
    else { std::fprintf(stderr, "unknown command\n"); r = 2; }
  }
  M.unload();
  return r;
}
