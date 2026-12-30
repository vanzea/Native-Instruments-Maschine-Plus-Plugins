// KROES - a patch: the parameter values, the step pattern, the modulation matrix, four macros, a chord, the recipes
// of the prints it plays, and (for a kit) a patch per key. Stored as JSON; only values that differ from the
// defaults are written, choices by their label.
#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "kr_json.h"
#include "kr_params.h"

namespace kr {

// modulation sources of the matrix
enum ModSrc { MS_NONE = -1, MS_VEL, MS_KEY, MS_WHEEL, MS_AFTER, MS_BEND, MS_MOD1, MS_MOD2, MS_LFO1, MS_LFO2, MS_PAT, MS_RAND, MS_AMP, NUM_MS };
inline const char* modSrcName(int s) {
  static const char* N[NUM_MS] = {"velocity", "key", "wheel", "aftertouch", "bend", "mod1", "mod2", "lfo1", "lfo2", "pattern", "random", "amp"};
  return s >= 0 && s < NUM_MS ? N[s] : "none";
}
inline int modSrcIndex(const std::string& s) { for (int i = 0; i < NUM_MS; i++) if (s == modSrcName(i)) return i; return MS_NONE; }

struct MatrixSlot { int src = MS_NONE, dst = -1; float amt = 0; };   // amt: in the destination's 0..1 range, per unit of source
struct MacroTarget { int param = -1; float from = 0, to = 0; };       // the destination's value at macro 0 and at macro 1
struct Macro { std::string name; std::vector<MacroTarget> targets; };

// ---------------------------------------------------------------- the recipes of the prints
// What a patch renders into buffers when it loads. Every field's default is the original engine's value, so a patch
// that leaves them alone prints what the original did.

// the chord print (the GDT-1 stab's sample): per note two copies of a harmonic wave (1/n rolled off by e^(-n/bright),
// random phases), detuned apart and drifting; a breath of band-passed noise; two low-passes, a high-pass, a tanh,
// an envelope; printed `up` semitones higher at a low rate and bit depth (the voice plays it back `up` lower)
struct ChordRecipe {
  std::vector<int> notes; int up = 7; uint32_t seed = 1; bool sub = false; double detune = 10;
  int harmonics = 48; double bright = 24, drift = 1, noise = 0.02;
  double tone = 2400, lowcut = 92, drive = 2.6;
  double attack = 0.007, decay = 0.17, sustain = 0.3, hold = 1.25, release = 0.3, length = 2.6;
  int bits = 12; double rate = 22050;
};
// copy generations (xerrox/unit): a four-partial tone and five copies of it, each held, requantised, hissier and
// duller than the last
struct CopyRecipe { uint32_t seed = 3; double pitch = 0, length = 4, tremolo = 0.4, wear = 1, hiss = 1, dull = 1; };
// data bursts (xerrox/unit): blocks of ramps, steps, noise and gaps
struct DataRecipe { uint32_t seed = 5; int count = 3; double length = 1, block = 1, ramps = 1, steps = 1, noise = 1, gaps = 1; };
// HAZE (Rumble Rack): eight drifting harmonics over filtered noise
struct HazeRecipe { uint32_t seed = 0x11; double hz = 92.5, tone = 1, noise = 1, color = 0.06, drift = 1, bright = 1.15, length = 4; };
// METAL (Rumble Rack): struck inharmonic bars
struct MetalRecipe { uint32_t seed = 0x22; int bars = 12; double pitch = 0, spread = 1, decay = 1, ring = 1.3, length = 4; };
struct Prints { ChordRecipe chord; CopyRecipe copy; DataRecipe data; HazeRecipe haze; MetalRecipe metal; };

// the recipes' fields, for the JSON, the cache keys and the editor (the chord's notes are edited apart)
enum PrintKind { PR_CHORD, PR_COPY, PR_DATA, PR_HAZE, PR_METAL, NUM_PRINTS };
inline const char* printName(int k) { static const char* N[NUM_PRINTS] = {"chord", "copy", "data", "haze", "metal"}; return k >= 0 && k < NUM_PRINTS ? N[k] : ""; }
struct PrintField {
  int print; const char* id; const char* label; int kind;   // kind: K_LIN, K_LOG, K_INT, K_BOOL; a seed is K_INT up to 2^32-1
  double min, max; const char* unit; const char* tip;
  double (*get)(const Prints&); void (*set)(Prints&, double);
  double def() const { static const Prints d; return get(d); }
  bool seed() const { return max > 1e9; }
};
#define KR_PF(P, M, T) [](const Prints& x) { return (double)x.P.M; }, [](Prints& x, double v) { x.P.M = (T)v; }
inline const std::vector<PrintField>& printFields() {
  static const std::vector<PrintField> F = {
    {PR_CHORD, "seed", "Seed", K_INT, 0, 4294967295.0, "", "the random phases, detunes and drift", KR_PF(chord, seed, uint32_t)},
    {PR_CHORD, "up", "Printed up", K_INT, -24, 24, "st", "rendered this much higher and played back as much lower: darker, slower, grainier", KR_PF(chord, up, int)},
    {PR_CHORD, "sub", "Sub octave", K_BOOL, 0, 1, "", "the lowest note once more an octave down", KR_PF(chord, sub, bool)},
    {PR_CHORD, "detune", "Detune", K_LIN, 0, 50, "ct", "the two copies of each note this far apart (0: a random 5 to 15 cents)", KR_PF(chord, detune, double)},
    {PR_CHORD, "drift", "Drift", K_LIN, 0, 4, "", "how far the copies wander from their detune", KR_PF(chord, drift, double)},
    {PR_CHORD, "harmonics", "Harmonics", K_INT, 1, 128, "", "harmonics per note", KR_PF(chord, harmonics, int)},
    {PR_CHORD, "bright", "Brightness", K_LOG, 1, 200, "", "the harmonics' roll-off: higher keeps more of them", KR_PF(chord, bright, double)},
    {PR_CHORD, "noise", "Noise", K_LOG, 0, 0.5, "", "the breath of band-passed noise under the notes", KR_PF(chord, noise, double)},
    {PR_CHORD, "tone", "Tone", K_LOG, 200, 16000, "Hz", "the two low-passes (the second 1.2 times higher)", KR_PF(chord, tone, double)},
    {PR_CHORD, "lowcut", "Low cut", K_LOG, 10, 2000, "Hz", "the high-pass", KR_PF(chord, lowcut, double)},
    {PR_CHORD, "drive", "Drive", K_LOG, 0.1, 20, "", "the tanh saturation", KR_PF(chord, drive, double)},
    {PR_CHORD, "attack", "Attack", K_LOG, 0.0005, 2, "s", "", KR_PF(chord, attack, double)},
    {PR_CHORD, "decay", "Decay", K_LOG, 0.005, 5, "s", "the time constant of the fall to the sustain level", KR_PF(chord, decay, double)},
    {PR_CHORD, "sustain", "Sustain", K_LIN, 0, 1, "", "", KR_PF(chord, sustain, double)},
    {PR_CHORD, "hold", "Release at", K_LOG, 0.05, 20, "s", "when the release starts", KR_PF(chord, hold, double)},
    {PR_CHORD, "release", "Release", K_LOG, 0.005, 10, "s", "the time constant of the fade out", KR_PF(chord, release, double)},
    {PR_CHORD, "length", "Length", K_LOG, 0.1, 20, "s", "the print's length", KR_PF(chord, length, double)},
    {PR_CHORD, "bits", "Bits", K_INT, 2, 24, "", "", KR_PF(chord, bits, int)},
    {PR_CHORD, "rate", "Print rate", K_LOG, 4000, 96000, "Hz", "the sample rate it is printed at", KR_PF(chord, rate, double)},
    {PR_COPY, "seed", "Seed", K_INT, 0, 4294967295.0, "", "the tone's pitch, partials and wobble, the copies' hiss", KR_PF(copy, seed, uint32_t)},
    {PR_COPY, "pitch", "Pitch", K_LOG, 0, 2000, "Hz", "the tone's pitch (0: 170 to 300 Hz from the seed)", KR_PF(copy, pitch, double)},
    {PR_COPY, "length", "Length", K_LOG, 0.2, 20, "s", "", KR_PF(copy, length, double)},
    {PR_COPY, "tremolo", "Wobble", K_LIN, 0, 1, "", "the slow amplitude wobble of each partial", KR_PF(copy, tremolo, double)},
    {PR_COPY, "wear", "Wear", K_LOG, 0.1, 4, "", "how much each copy loses: fewer samples and levels", KR_PF(copy, wear, double)},
    {PR_COPY, "hiss", "Hiss", K_LOG, 0, 10, "", "the noise each copy adds", KR_PF(copy, hiss, double)},
    {PR_COPY, "dull", "Dullness", K_LOG, 0.25, 8, "", "how much each copy loses its top", KR_PF(copy, dull, double)},
    {PR_DATA, "seed", "Seed", K_INT, 0, 4294967295.0, "", "", KR_PF(data, seed, uint32_t)},
    {PR_DATA, "count", "Bursts", K_INT, 1, 6, "", "how many bursts (the oscillator's Index picks one)", KR_PF(data, count, int)},
    {PR_DATA, "length", "Length", K_LOG, 0.1, 10, "", "the bursts' lengths (x the original 0.4 to 1.2 s)", KR_PF(data, length, double)},
    {PR_DATA, "block", "Block size", K_LOG, 0.05, 20, "", "the length of each ramp, step, noise or gap (x the original)", KR_PF(data, block, double)},
    {PR_DATA, "ramps", "Ramps", K_LIN, 0, 4, "", "how often a block is a ramp", KR_PF(data, ramps, double)},
    {PR_DATA, "steps", "Steps", K_LIN, 0, 4, "", "how often a block is a held level", KR_PF(data, steps, double)},
    {PR_DATA, "noise", "Noise", K_LIN, 0, 4, "", "how often a block is noise", KR_PF(data, noise, double)},
    {PR_DATA, "gaps", "Gaps", K_LIN, 0, 4, "", "how often a block is silence", KR_PF(data, gaps, double)},
    {PR_HAZE, "seed", "Seed", K_INT, 0, 4294967295.0, "", "", KR_PF(haze, seed, uint32_t)},
    {PR_HAZE, "hz", "Pitch", K_LOG, 20, 2000, "Hz", "the lowest harmonic", KR_PF(haze, hz, double)},
    {PR_HAZE, "tone", "Harmonics", K_LOG, 0, 8, "", "the level of the harmonics", KR_PF(haze, tone, double)},
    {PR_HAZE, "bright", "Roll-off", K_LIN, 0, 3, "", "how fast the higher harmonics fall away", KR_PF(haze, bright, double)},
    {PR_HAZE, "drift", "Drift", K_LOG, 0.05, 20, "", "how fast the harmonics swell and fade", KR_PF(haze, drift, double)},
    {PR_HAZE, "noise", "Noise", K_LOG, 0, 8, "", "the level of the noise under them", KR_PF(haze, noise, double)},
    {PR_HAZE, "color", "Noise colour", K_LOG, 0.005, 1, "", "the noise's low-pass (higher: brighter)", KR_PF(haze, color, double)},
    {PR_HAZE, "length", "Length", K_LOG, 0.5, 30, "s", "", KR_PF(haze, length, double)},
    {PR_METAL, "seed", "Seed", K_INT, 0, 4294967295.0, "", "", KR_PF(metal, seed, uint32_t)},
    {PR_METAL, "bars", "Bars", K_INT, 1, 64, "", "how many bars are struck", KR_PF(metal, bars, int)},
    {PR_METAL, "pitch", "Pitch", K_LOG, 0, 2000, "Hz", "the bars' base pitch (0: 180 to 270 Hz from the seed)", KR_PF(metal, pitch, double)},
    {PR_METAL, "spread", "Spread", K_LOG, 0, 4, "", "how far the bars' pitches spread", KR_PF(metal, spread, double)},
    {PR_METAL, "decay", "Decay", K_LOG, 0.05, 10, "", "how long they ring (x the original 0.4 to 2.8 s)", KR_PF(metal, decay, double)},
    {PR_METAL, "ring", "Roll-off", K_LIN, 0, 3, "", "how fast the higher modes fall away", KR_PF(metal, ring, double)},
    {PR_METAL, "length", "Length", K_LOG, 0.5, 30, "s", "", KR_PF(metal, length, double)},
  };
  return F;
}
#undef KR_PF
// a recipe as text: what the cache knows it by
inline std::string printKey(const Prints& p, int kind) {
  std::string k = printName(kind);
  char b[40];
  if (kind == PR_CHORD) { k += "|"; for (int n : p.chord.notes) { k += std::to_string(n); k += ","; } }
  for (const auto& f : printFields()) if (f.print == kind) { std::snprintf(b, sizeof b, "|%.9g", f.get(p)); k += b; }
  return k;
}

struct Patch;
using PatchPtr = std::shared_ptr<const Patch>;
struct KitPiece { int key = 36; std::string name; int note = -1; float vel = 1; PatchPtr patch; };

constexpr int PAT_MAX = 32, MATRIX_SLOTS = 8, NUM_MACROS = 4;

struct Patch {
  std::string name = "Init", category = "Synth", engine, info;
  std::vector<std::string> tags;
  std::array<float, NUM_PARAMS> v;
  std::array<float, PAT_MAX> patGate, patPitch, patPan;
  std::array<MatrixSlot, MATRIX_SLOTS> matrix;
  std::array<Macro, NUM_MACROS> macros;
  int wheel = 0;                  // the mod wheel adds to this macro (1..4; 0: the wheel is only a matrix source)
  float trim = 0;                 // the preset's output trim (dB, after the rack): brings quiet sounds to a playable level
  std::vector<float> chord;       // chord mode: intervals in semitones (the played key is 0)
  Prints prints;
  std::vector<KitPiece> kit;      // kit mode: the pieces

  Patch() {
    for (int i = 0; i < NUM_PARAMS; i++) v[(size_t)i] = param(i).def;
    patGate.fill(1); patPitch.fill(0); patPan.fill(0);
  }
  float get(int p) const { return v[(size_t)p]; }
  void set(int p, float x) { v[(size_t)p] = param(p).clamp(x); }
  // set a parameter as its control does: a macro that moves it keeps moving it from the new value (its range shifts
  // along), so a parameter a macro sets still answers its own knob
  void setFromControl(int p, float x) {
    const float old = v[(size_t)p]; set(p, x); const float now = v[(size_t)p];
    if (now == old) return;
    const ParamInfo& pi = param(p);
    for (Macro& m : macros)
      for (MacroTarget& t : m.targets) {
        if (t.param != p) continue;
        if (pi.discrete()) { if (t.from == old) t.from = now; continue; }
        const double d = pi.toNorm(now) - pi.toNorm(old);
        t.to = pi.clamp((float)pi.fromNorm(pi.toNorm(t.to) + d));
        t.from = t.from == old ? now : pi.clamp((float)pi.fromNorm(pi.toNorm(t.from) + d));
      }
  }
  bool set(const std::string& id, float x) { const int p = paramIndex(id); if (p < 0) return false; set(p, x); return true; }
  const KitPiece* piece(int key) const { for (const auto& k : kit) if (k.key == key) return &k; return nullptr; }

  // ---------------------------------------------------------------- JSON
  JV json() const;
  static std::shared_ptr<Patch> fromJson(const JV& j, std::string* err = nullptr);
};

inline JV paramValueJson(int p, float x) {
  const ParamInfo& pi = param(p);
  if (pi.kind == K_ENUM) return JV(choiceLabel(pi, (int)x));
  if (pi.kind == K_BOOL) return JV(x > 0.5f);
  if (pi.kind == K_INT) return JV((double)(int)x);
  return JV((double)x);
}
inline bool paramValueFromJson(int p, const JV& j, float& out) {
  const ParamInfo& pi = param(p);
  if (j.isNum()) { out = pi.clamp((float)j.num()); return true; }
  if (j.isBool()) { out = j.truthy() ? 1.f : 0.f; return true; }
  if (j.isStr() && pi.kind == K_ENUM) {
    const int n = choiceCount(pi);
    for (int i = 0; i < n; i++) if (choiceLabel(pi, i) == j.str()) { out = (float)i; return true; }
  }
  return false;
}

inline JV Patch::json() const {
  JV o = JV::object();
  o.set("kroes", 1);
  o.set("name", name); o.set("category", category);
  if (!engine.empty()) o.set("engine", engine);
  if (!info.empty()) o.set("info", info);
  if (!tags.empty()) { JV t = JV::array(); for (const auto& s : tags) t.push(JV(s)); o.set("tags", t); }
  JV ps = JV::object();
  for (int i = 0; i < NUM_PARAMS; i++) if (v[(size_t)i] != param(i).def) ps.set(param(i).id, paramValueJson(i, v[(size_t)i]));
  o.set("params", ps);
  bool patUsed = false;
  for (int i = 0; i < PAT_MAX; i++) if (patGate[(size_t)i] != 1 || patPitch[(size_t)i] != 0 || patPan[(size_t)i] != 0) patUsed = true;
  if (patUsed) {
    const int n = (int)v[kp::PAT_STEPS];
    JV pj = JV::object(); JV g = JV::array(), pi = JV::array(), pn = JV::array();
    for (int i = 0; i < n; i++) { g.push((double)patGate[(size_t)i]); pi.push((double)patPitch[(size_t)i]); pn.push((double)patPan[(size_t)i]); }
    pj.set("gate", g); pj.set("pitch", pi); pj.set("pan", pn); o.set("pattern", pj);
  }
  JV mx = JV::array();
  for (const auto& s : matrix) if (s.src != MS_NONE && s.dst >= 0) { JV m = JV::object(); m.set("src", modSrcName(s.src)); m.set("dst", param(s.dst).id); m.set("amount", (double)s.amt); mx.push(m); }
  if (mx.size()) o.set("matrix", mx);
  JV mc = JV::array(); bool anyMacro = false;
  for (const auto& m : macros) {
    JV mj = JV::object(); mj.set("name", m.name); JV ts = JV::array();
    for (const auto& t : m.targets) { JV tj = JV::object(); tj.set("param", param(t.param).id); tj.set("from", paramValueJson(t.param, t.from)); tj.set("to", paramValueJson(t.param, t.to)); ts.push(tj); }
    mj.set("targets", ts); mc.push(mj);
    if (!m.name.empty() || !m.targets.empty()) anyMacro = true;
  }
  if (anyMacro) o.set("macros", mc);
  if (wheel) o.set("wheel", wheel);
  if (trim != 0) o.set("trim", trim);
  if (!chord.empty()) { JV c = JV::array(); for (float x : chord) c.push((double)x); o.set("chord", c); }
  // prints: the chord's notes, and the fields that differ from the originals'
  JV pr = JV::object();
  for (int kind = 0; kind < NUM_PRINTS; kind++) {
    JV r = JV::object(); bool any = false;
    if (kind == PR_CHORD && !prints.chord.notes.empty()) { JV ns = JV::array(); for (int n : prints.chord.notes) ns.push(n); r.set("notes", ns); any = true; }
    for (const auto& f : printFields()) {
      if (f.print != kind || f.get(prints) == f.def()) continue;
      if (f.kind == K_BOOL) r.set(f.id, f.get(prints) > 0.5); else r.set(f.id, f.get(prints));
      any = true;
    }
    if (any) pr.set(printName(kind), r);
  }
  if (pr.size()) o.set("prints", pr);
  if (!kit.empty()) {
    JV k = JV::array();
    for (const auto& p : kit) {
      JV kj = JV::object(); kj.set("key", p.key); if (!p.name.empty()) kj.set("name", p.name); if (p.note >= 0) kj.set("note", p.note); if (p.vel != 1) kj.set("vel", (double)p.vel);
      if (p.patch) kj.set("patch", p.patch->json());
      k.push(kj);
    }
    o.set("kit", k);
  }
  return o;
}

inline std::shared_ptr<Patch> Patch::fromJson(const JV& j, std::string* err) {
  auto p = std::make_shared<Patch>();
  if (!j.isObj()) { if (err) *err = "a patch is a JSON object"; return nullptr; }
  if (j["name"].isStr()) p->name = j["name"].str();
  if (j["category"].isStr()) p->category = j["category"].str();
  if (j["engine"].isStr()) p->engine = j["engine"].str();
  if (j["info"].isStr()) p->info = j["info"].str();
  for (const JV& t : j["tags"].elems()) if (t.isStr()) p->tags.push_back(t.str());
  for (const auto& kv : j["params"].items()) {
    const int i = paramIndex(kv.first);
    if (i < 0) { if (err) *err += "unknown parameter " + kv.first + "; "; continue; }
    float x; if (paramValueFromJson(i, kv.second, x)) p->v[(size_t)i] = x; else if (err) *err += "bad value for " + kv.first + "; ";
  }
  const JV& pat = j["pattern"];
  if (pat.isObj()) {
    auto lane = [&](const char* k, std::array<float, PAT_MAX>& a) { size_t i = 0; for (const JV& x : pat[k].elems()) { if (i < (size_t)PAT_MAX) a[i++] = (float)x.num(); } };
    lane("gate", p->patGate); lane("pitch", p->patPitch); lane("pan", p->patPan);
  }
  size_t ms = 0;
  for (const JV& m : j["matrix"].elems()) {
    if (ms >= (size_t)MATRIX_SLOTS) break;
    MatrixSlot s; s.src = modSrcIndex(m["src"].str()); s.dst = paramIndex(m["dst"].str()); s.amt = (float)m.n("amount");
    if (s.src != MS_NONE && s.dst >= 0) p->matrix[ms++] = s; else if (err) *err += "bad matrix slot; ";
  }
  size_t mi = 0;
  for (const JV& m : j["macros"].elems()) {
    if (mi >= (size_t)NUM_MACROS) break;
    Macro& M = p->macros[mi++]; M.name = m["name"].str();
    for (const JV& t : m["targets"].elems()) {
      MacroTarget mt; mt.param = paramIndex(t["param"].str());
      if (mt.param < 0) { if (err) *err += "unknown macro target " + t["param"].str() + "; "; continue; }
      float a = param(mt.param).def, b = a; paramValueFromJson(mt.param, t["from"], a); paramValueFromJson(mt.param, t["to"], b);
      mt.from = a; mt.to = b; M.targets.push_back(mt);
    }
  }
  if (j["wheel"].isNum()) p->wheel = std::max(0, std::min(4, (int)j.n("wheel")));
  if (j["trim"].isNum()) p->trim = (float)std::max(-60.0, std::min(60.0, j.n("trim")));
  for (const JV& c : j["chord"].elems()) p->chord.push_back((float)c.num());
  const JV& pr = j["prints"];
  if (pr.isObj()) {
    for (int kind = 0; kind < NUM_PRINTS; kind++) {
      const JV& r = pr[printName(kind)];
      if (!r.isObj()) continue;
      if (kind == PR_CHORD) { p->prints.chord.notes.clear(); for (const JV& n : r["notes"].elems()) p->prints.chord.notes.push_back((int)n.num()); }
      for (const auto& f : printFields()) {
        if (f.print != kind || !r.has(f.id)) continue;
        const JV& x = r[f.id];
        double v = x.isBool() ? (x.truthy() ? 1 : 0) : x.num();
        v = std::max(f.min, std::min(f.max, v));
        if (f.kind == K_INT || f.kind == K_BOOL) v = std::floor(v + 0.5);
        f.set(p->prints, v);
      }
    }
    // (the first format: the seeds and the haze's pitch beside the chord)
    if (pr["copySeed"].isNum()) p->prints.copy.seed = (uint32_t)pr.n("copySeed");
    if (pr["dataSeed"].isNum()) p->prints.data.seed = (uint32_t)pr.n("dataSeed");
    if (pr["hazeSeed"].isNum()) p->prints.haze.seed = (uint32_t)pr.n("hazeSeed");
    if (pr["metalSeed"].isNum()) p->prints.metal.seed = (uint32_t)pr.n("metalSeed");
    if (pr["hazeHz"].isNum()) p->prints.haze.hz = pr.n("hazeHz");
  }
  for (const JV& k : j["kit"].elems()) {
    KitPiece kp; kp.key = (int)k.n("key"); kp.name = k["name"].str(); kp.note = k["note"].isNum() ? (int)k.n("note") : -1; kp.vel = k["vel"].isNum() ? (float)k.n("vel") : 1.f;
    if (k["patch"].isObj()) kp.patch = fromJson(k["patch"], err);
    if (kp.patch) p->kit.push_back(kp);
  }
  return p;
}

}  // namespace kr
