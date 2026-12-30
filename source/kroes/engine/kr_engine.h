// KROES - the engine: notes in, stereo out. It plays one program (a patch, or a kit of patches) with up to 24 voices
// in five play modes, applies the macros and the mod wheel, runs the rack, and changes programs without stopping:
// a new program is staged from another thread (built there, with its rack material), the audio thread swaps it in
// at the start of a block, and whatever it retires is handed back to be freed off the audio thread.
//
// Threads: stage() and collect() from one non-audio thread (or the same thread as process(), as the tests do);
// note, controller and process calls from the audio thread.
#pragma once
#include <atomic>

#include "kr_rack.h"
#include "kr_voice.h"

namespace kr {

class Engine {
 public:
  static constexpr int MAX_VOICES = 24, MAX_EVENTS = 512;

  explicit Engine(double sampleRate = 48000, int maxBlock = 1024) { prepare(sampleRate, maxBlock); }
  ~Engine() { delete pending_.exchange(nullptr); delete trash_.exchange(nullptr); }

  void prepare(double sampleRate, int maxBlock) {
    sr_ = sampleRate; maxBlock_ = std::max(16, maxBlock);
    S_.sr = sr_;
    for (auto& v : voices_) { v = std::make_unique<Voice>(); v->allocate(sr_); }
    for (int c = 0; c < 2; c++) dry_[c].assign((size_t)maxBlock_, 0.f);
    duck_.assign((size_t)maxBlock_, 1.f);
    rack_.prepare(sr_, maxBlock_);
    events_.reserve(MAX_EVENTS);
  }
  double sampleRate() const { return sr_; }
  int latency() const { return rack_.lim.la; }   // frames: the master limiter's look-ahead (the same with the master off)

  // ---------------------------------------------------------------- programs
  // a program for this engine (built for its sample rate); call off the audio thread
  void stage(ProgramPtr p) {
    auto* pd = new Pending();
    pd->prog = std::move(p);
    if (pd->prog) {
      const Program& P = *pd->prog;
      if (P.spaceK != stagedSpaceK_) { stagedSpaceK_ = P.spaceK; pd->space = P.spaceK ? std::make_shared<Convolver>(P.spaceK, P.spaceInputs) : nullptr; pd->newSpace = true; }
      if (P.springK != stagedSpringK_) { stagedSpringK_ = P.springK; pd->spring = P.springK ? std::make_shared<Convolver>(P.springK, 1) : nullptr; pd->newSpring = true; }
    }
    // a program the audio thread has not taken yet is replaced; the stages it brought are still to come, so the new
    // one brings them when it has none of its own (it has the same kernels: they are what was staged last)
    Pending* old = pending_.exchange(nullptr, std::memory_order_acq_rel);
    if (old) {
      if (old->newSpace && !pd->newSpace) { pd->space = std::move(old->space); pd->newSpace = true; }
      if (old->newSpring && !pd->newSpring) { pd->spring = std::move(old->spring); pd->newSpring = true; }
    }
    pending_.store(pd, std::memory_order_release);
    delete old;   // (off the audio thread)
  }
  // free what the audio thread has retired (call off the audio thread, regularly)
  void collect() { delete trash_.exchange(nullptr); }
  ProgramPtr program() const { return prog_; }

  // ---------------------------------------------------------------- performance (audio thread; offset: frames into the next block)
  void noteOn(int key, double velocity, int offset = 0) { push({offset, EV_ON, key, (float)velocity}); }
  void noteOff(int key, int offset = 0) { push({offset, EV_OFF, key, 0}); }
  void sustain(bool down, int offset = 0) { push({offset, EV_SUSTAIN, 0, down ? 1.f : 0.f}); }
  void allNotesOff(int offset = 0) { push({offset, EV_ALLOFF, 0, 0}); }
  void allSoundOff() { for (auto& v : voices_) if (v->active) { v->active = false; v->prog.reset(); v->hold.reset(); } held_.clear(); sustained_.clear(); }
  void pitchBend(double b) { S_.bend = clampv(b, -1.0, 1.0); }
  void modWheel(double w) { const double c = clampv(w, 0.0, 1.0); if (c != S_.wheel) { S_.wheel = c; macrosDirty_ = true; } }
  void aftertouch(double a) { S_.after = clampv(a, 0.0, 1.0); }
  void setMacro(int i, double v) { if (i >= 0 && i < NUM_MACROS && v != macro_[i]) { macro_[i] = clampv(v, 0.0, 1.0); macrosDirty_ = true; } }
  double macro(int i) const { return i >= 0 && i < NUM_MACROS ? macro_[i] : 0; }
  void setTempo(double bpm) { S_.bpm = clampv(bpm, 20.0, 400.0); rack_.bpm = S_.bpm; }
  int activeVoices() const { int n = 0; for (auto& v : voices_) if (v->active) n++; return n; }

  // ---------------------------------------------------------------- audio
  void process(float* L, float* R, int n) {
    NoDenormals nd;
    while (n > 0) {
      const int m = std::min(n, maxBlock_);
      block(L, R, m);
      L += m; R += m; n -= m;
      for (auto& e : events_) e.offset -= m;
    }
  }

 private:
  enum { EV_ON, EV_OFF, EV_SUSTAIN, EV_ALLOFF };
  struct Event { int offset, type, key; float val; };
  struct Pending { ProgramPtr prog; std::shared_ptr<Convolver> space, spring; bool newSpace = false, newSpring = false; };
  struct Trash { std::vector<ProgramPtr> progs; std::shared_ptr<Convolver> space, spring; };

  void push(const Event& e) { if (events_.size() < (size_t)MAX_EVENTS) events_.push_back(e); }

  // pick up a staged program (only when the last trash was collected: nothing is ever freed here)
  void adopt() {
    if (!pending_.load(std::memory_order_relaxed) || trash_.load(std::memory_order_acquire)) { reapRetired(); return; }
    Pending* p = pending_.exchange(nullptr, std::memory_order_acq_rel);
    if (!p) return;
    Trash* t = new Trash();   // (allocated here once per program change; small)
    if (p->prog) {
      const bool sameIdentity = prog_ && prog_->identity == p->prog->identity;
      if (prog_) retired_.push_back(prog_);
      prog_ = p->prog;
      macrosDirty_ = true;
      if (sameIdentity) for (auto& v : voices_) if (v->active && v->identity == prog_->identity) v->follow(prog_, prog_->live.data());
      // kit pieces being edited keep sounding with their new values
      if (sameIdentity) for (auto& v : voices_) if (v->active && v->prog && v->prog != prog_) for (const auto& kp_ : prog_->kit) if (kp_ && kp_->identity == v->identity) { v->follow(kp_, kp_->live.data()); break; }
    }
    if (p->newSpace) { t->space = rack_.space; rack_.space = p->space; }
    if (p->newSpring) { t->spring = rack_.spring; rack_.spring = p->spring; }
    p->space.reset(); p->spring.reset(); p->prog.reset();
    t->progs.reserve(retired_.size());
    reapRetired(t);
    Trash* old = trash_.exchange(t, std::memory_order_acq_rel); (void)old;   // (null: checked above)
    delete p;   // (holds nothing now)
  }
  // retired programs that no voice plays any more go to the trash (if there is room for them now); a kit's pieces count
  // (a piece outliving its kit would be freed here, on the audio thread, when its last note ends)
  static bool unused(const ProgramPtr& p) {
    if (p.use_count() != 1) return false;
    for (const auto& k : p->kit) if (k && k.use_count() != 1) return false;
    return true;
  }
  void reapRetired(Trash* t = nullptr) {
    if (retired_.empty()) return;
    if (!t) {
      if (trash_.load(std::memory_order_acquire)) return;
      bool any = false; for (auto& r : retired_) if (unused(r)) any = true;
      if (!any) return;
      t = new Trash(); t->progs.reserve(retired_.size());
      for (size_t i = 0; i < retired_.size();) { if (unused(retired_[i])) { t->progs.push_back(std::move(retired_[i])); retired_.erase(retired_.begin() + (std::ptrdiff_t)i); } else i++; }
      trash_.store(t, std::memory_order_release);
      return;
    }
    for (size_t i = 0; i < retired_.size();) { if (unused(retired_[i])) { t->progs.push_back(std::move(retired_[i])); retired_.erase(retired_.begin() + (std::ptrdiff_t)i); } else i++; }
  }
  // the patch's values with its macros (and the wheel) applied
  void applyMacros() {
    macrosDirty_ = false;
    if (!prog_) return;
    const Patch& P = *prog_->patch;
    std::copy(P.v.begin(), P.v.end(), prog_->live.begin());
    for (int m = 0; m < NUM_MACROS; m++) {
      const double x = clampv(macro_[m] + (P.wheel == m + 1 ? S_.wheel : 0.0), 0.0, 1.0);
      for (const MacroTarget& t : P.macros[(size_t)m].targets) {
        if (t.param < 0) continue;
        const ParamInfo& pi = param(t.param);
        float val;
        if (pi.discrete()) val = x < 0.5 ? t.from : t.to;
        else val = (float)pi.fromNorm(pi.toNorm(t.from) + (pi.toNorm(t.to) - pi.toNorm(t.from)) * x);
        prog_->live[(size_t)t.param] = pi.clamp(val);
      }
    }
    prog_->liveVersion++;
  }

  // ---------------------------------------------------------------- notes
  Voice* freeVoice() {
    Voice* best = nullptr;
    for (auto& v : voices_) if (!v->active) return v.get();
    for (auto& v : voices_) if (v->killing && (!best || v->age < best->age)) best = v.get();   // the oldest fading voice
    if (!best) for (auto& v : voices_) if (!best || v->age < best->age) best = v.get();
    best->active = false; best->prog.reset(); best->hold.reset();
    return best;
  }
  void limitVoices(int maxv, uint64_t identity) {
    int n = 0; for (auto& v : voices_) if (v->active && !v->killing && v->identity == identity) n++;
    while (n >= maxv) {
      Voice* old = nullptr;
      for (auto& v : voices_) if (v->active && !v->killing && v->identity == identity && (!old || (!v->gate && old->gate) || (v->gate == old->gate && v->age < old->age))) old = v.get();
      if (!old) break;
      old->kill(); n--;
    }
  }
  void chokeGroup(int group, const Voice* except) {
    if (group <= 0) return;
    for (auto& v : voices_) if (v.get() != except && v->active && !v->killing && v->choke == group) v->kill();
  }
  Voice* startVoice(const ProgramPtr& p, int key, double pitch, double vel, double pan) {
    const float* base = p->live.data();
    const int maxv = std::max(1, (int)base[kp::PLAY_VOICES]);
    limitVoices(maxv, p->identity);
    Voice* v = freeVoice();
    v->start(p, base, p->liveVersion, key, pitch, vel, false, S_, ++noteCount_ * 2654435761u + 0x9E3779B9u);
    v->age = ++ageClock_; v->pan0 = pan;
    chokeGroup(v->choke, v);
    if (v->duck == DK_DUCKS) duckHit();
    return v;
  }
  void duckHit() { duckT_ = 0; duckOn_ = true; }

  void onNote(int key, double vel) {
    if (!prog_) return;
    const float* top = prog_->live.data();
    const int mode = (int)top[kp::PLAY_MODE];
    if (mode == PM_KIT) {
      if (key < 0 || key > 127 || !prog_->kit[(size_t)key]) return;
      const ProgramPtr& pc = prog_->kit[(size_t)key];
      const int note = prog_->kitNote[(size_t)key] >= 0 ? prog_->kitNote[(size_t)key] : key;
      startVoice(pc, key, note, vel * prog_->kitVel[(size_t)key], 0);
      held_.push_back(key);
      return;
    }
    if (mode == PM_MONO || mode == PM_DRONE) {
      const bool legato = !held_.empty() || (mode == PM_DRONE && mono_ && mono_->active && !mono_->killing);
      held_.erase(std::remove(held_.begin(), held_.end(), key), held_.end()); held_.push_back(key);
      if (legato && mono_ && mono_->active && !mono_->killing && mono_->identity == prog_->identity) {
        mono_->start(prog_, prog_->live.data(), prog_->liveVersion, key, key, vel, true, S_, 0);
        if (mode == PM_DRONE) { mono_->gate = true; mono_->amp.trigger(true); }
        return;
      }
      if (mono_ && mono_->active) mono_->kill();
      mono_ = startVoice(prog_, key, key, vel, 0);
      return;
    }
    if (mode == PM_CHORD) {
      const auto& iv = prog_->patch->chord; const int n = iv.empty() ? 1 : (int)iv.size(); const double spr = top[kp::PLAY_CSPREAD];
      for (int i = 0; i < n; i++) startVoice(prog_, key, key + (iv.empty() ? 0 : iv[(size_t)i]), vel, n > 1 ? spr * ((double)i / (n - 1) * 2 - 1) : 0);
      held_.push_back(key);
      return;
    }
    startVoice(prog_, key, key, vel, 0);
    held_.push_back(key);
  }
  void onNoteOff(int key) {
    if (!prog_) return;
    if (sustain_) { if (std::find(sustained_.begin(), sustained_.end(), key) == sustained_.end()) sustained_.push_back(key); return; }
    release(key);
  }
  void release(int key) {
    const int mode = prog_ ? (int)prog_->live[kp::PLAY_MODE] : PM_POLY;
    auto it = std::find(held_.begin(), held_.end(), key);
    if (it == held_.end()) return;
    held_.erase(it);
    if (mode == PM_MONO || mode == PM_DRONE) {
      if (!mono_ || !mono_->active || mono_->key != key) return;
      if (!held_.empty()) { const int back = held_.back(); mono_->start(prog_, prog_->live.data(), prog_->liveVersion, back, back, mono_->vel, true, S_, 0); return; }
      if (mono_->P_(kp::PLAY_TRIGGER) == TR_GATED || mode == PM_DRONE) mono_->release();
      return;
    }
    if (std::find(held_.begin(), held_.end(), key) != held_.end()) return;   // the same key is still held twice
    for (auto& v : voices_) if (v->active && v->gate && v->key == key && v->I_(kp::PLAY_TRIGGER) == TR_GATED) v->release();
  }
  void onSustain(bool down) {
    sustain_ = down;
    if (!down) { std::vector<int> keys; keys.swap(sustained_); for (int k : keys) release(k); }
  }
  void onAllOff() {
    sustain_ = false; sustained_.clear(); held_.clear();
    for (auto& v : voices_) if (v->active && v->gate) v->release();
  }

  // ---------------------------------------------------------------- one block (n <= maxBlock)
  void block(float* L, float* R, int n) {
    adopt();
    if (macrosDirty_) applyMacros();
    for (int c = 0; c < 2; c++) std::fill(dry_[c].begin(), dry_[c].begin() + n, 0.f);
    rack_.clear(n);
    Buses B{{dry_[0].data(), dry_[1].data()}, {rack_.echoIn[0].data(), rack_.echoIn[1].data()}, {rack_.spaceIn[0].data(), rack_.spaceIn[1].data()},
            {rack_.springIn[0].data(), rack_.springIn[1].data()}, {rack_.chrIn[0].data(), rack_.chrIn[1].data()}, {rack_.busIn[0].data(), rack_.busIn[1].data()}, duck_.data()};
    // events in time order, split the block at them
    std::stable_sort(events_.begin(), events_.end(), [](const Event& a, const Event& b) { return a.offset < b.offset; });
    int pos = 0; size_t e = 0;
    while (pos < n) {
      while (e < events_.size() && events_[e].offset <= pos) { apply(events_[e]); e++; }
      const int next = e < events_.size() ? std::min(n, std::max(pos + 1, events_[e].offset)) : n;
      const int len = next - pos;
      duckSegment(pos, len);
      for (auto& v : voices_) if (v->active) { v->render(len, B, pos, S_); }
      S_.clock += len;
      pos = next;
    }
    // events beyond this block stay for the next one
    events_.erase(events_.begin(), events_.begin() + (std::ptrdiff_t)e);
    if (mono_ && !mono_->active) mono_ = nullptr;
    // the rack
    std::copy(dry_[0].begin(), dry_[0].begin() + n, L); std::copy(dry_[1].begin(), dry_[1].begin() + n, R);
    if (prog_) {
      rack_.process(L, R, n, prog_->live.data(), true);
      if (prog_->patch->trim != 0) { const float g = (float)dbtoa(prog_->patch->trim); for (int i = 0; i < n; i++) { L[i] *= g; R[i] *= g; } }
    }
  }
  void apply(const Event& ev) {
    switch (ev.type) {
      case EV_ON: if (ev.val <= 0) onNoteOff(ev.key); else onNote(ev.key, ev.val); break;
      case EV_OFF: onNoteOff(ev.key); break;
      case EV_SUSTAIN: onSustain(ev.val > 0.5f); break;
      case EV_ALLOFF: onAllOff(); break;
    }
  }
  // the duck: voices that duck push the ducked ones down (3 ms in, held 45 ms, out with the release time)
  void duckSegment(int pos, int len) {
    const float* v = prog_ ? prog_->live.data() : nullptr;
    const double depth = v ? v[kp::MASTER_DUCK] : 0.5, rel = v ? std::max(0.01f, v[kp::MASTER_DUCKR]) / T60K : 0.06;
    const double aIn = 1 - std::exp(-1 / (0.003 * sr_)), aOut = 1 - std::exp(-1 / (rel * sr_));
    for (int i = 0; i < len; i++) {
      double target = 1;
      if (duckOn_) { target = 1 - depth; duckT_ += 1 / sr_; if (duckT_ > 0.045) duckOn_ = false; }
      duckG_ += (target - duckG_) * (target < duckG_ ? aIn : aOut);
      duck_[(size_t)(pos + i)] = (float)duckG_;
    }
  }

  double sr_ = 48000; int maxBlock_ = 1024;
  Shared S_;
  std::array<std::unique_ptr<Voice>, MAX_VOICES> voices_;
  std::vector<float> dry_[2], duck_;
  Rack rack_;
  ProgramPtr prog_;
  std::vector<ProgramPtr> retired_;
  std::atomic<Pending*> pending_{nullptr};
  std::atomic<Trash*> trash_{nullptr};
  std::shared_ptr<const ConvKernel> stagedSpaceK_, stagedSpringK_;
  std::vector<Event> events_;
  std::vector<int> held_, sustained_;
  bool sustain_ = false, macrosDirty_ = true;
  double macro_[NUM_MACROS] = {};
  Voice* mono_ = nullptr;
  uint64_t ageClock_ = 0; uint32_t noteCount_ = 0;
  bool duckOn_ = false; double duckT_ = 0, duckG_ = 1;
};

}  // namespace kr
