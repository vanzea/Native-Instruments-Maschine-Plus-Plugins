// KROES for Linux - the plug-in's knobs (ids, names, ranges and the text they show), the factory library by category,
// and what the relative knobs do to a preset. There is no VST3 in here: the test host uses the same definitions to
// check the plug-in against the engine played directly.
//
// The knobs come in pages of eight, the way the Maschine+ shows them:
//   1 sound    Category, Preset, Macro 1-4, Wheel, Volume
//   2 shape    Tune, Attack, Decay, Release, Cutoff, Resonance, Drive, Glide
//   3 effects  Echo, Echo time, Feedback, Space, Spring, Character, Width, Velocity
//   4 MIDI     Pitch bend, Sustain, Pressure (what the host's MIDI controllers move)
// Every knob on pages 2 and 3 is relative: in the middle it leaves the preset as it was made, and it turns from there
// towards less or more. A macro knob at 0 leaves the macro where the preset put it and turns it fully in at 1.
// Changing the preset keeps the knobs where they are.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "kroes.h"

namespace kl {

// ------------------------------------------------------------------------------------------------ the knobs
// The order is the order the host shows them in. An id never changes meaning: new knobs go at the end, and the
// saved state names its layout.
enum ParamId : int {
  P_CATEGORY, P_PRESET, P_MACRO1, P_MACRO2, P_MACRO3, P_MACRO4, P_WHEEL, P_VOLUME,   // page 1: the sound
  P_TUNE, P_ATTACK, P_DECAY, P_RELEASE, P_CUTOFF, P_RESO, P_DRIVE, P_GLIDE,          // page 2: shape
  P_ECHO, P_ECHOTIME, P_FEEDBACK, P_SPACE, P_SPRING, P_CHAR, P_WIDTH, P_VELOCITY,    // page 3: effects
  P_BEND, P_SUSTAIN, P_PRESSURE,                                                     // page 4: MIDI controllers
  NUM_PARAMS
};
constexpr int FIRST_TWEAK = P_TUNE, LAST_TWEAK = P_VELOCITY, NUM_TWEAKS = LAST_TWEAK - FIRST_TWEAK + 1;

// the categories, in the order of the KROES preset browser
inline const std::vector<std::string>& categories() {
  static const std::vector<std::string> c{"Kick", "Drums", "Percussion", "Kit", "Bass", "Lead", "Keys", "Pad", "Strings", "Choir", "Bed", "Effects"};
  return c;
}
// Echo time: the preset's own, or a note value (beats at the host's tempo)
inline const char* echoTimeName(int i) {
  static const char* N[9] = {"preset", "1/16", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2"};
  return N[std::max(0, std::min(8, i))];
}
inline double echoTimeBeats(int i) {
  static const double B[9] = {0, 0.25, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1, 1.5, 2};
  return B[std::max(0, std::min(8, i))];
}

struct ParamDef { const char* title; const char* shortTitle; int steps; double def; bool automate; };
// steps: 0 for a continuous knob; for Category and Preset the library decides (see Library::stepsOf)
inline ParamDef def(int id) {
  static const ParamDef D[NUM_PARAMS] = {
    {"Category", "Cat", 11, 0, true}, {"Preset", "Preset", 100, 0, true},
    {"Macro 1", "M1", 0, 0, true}, {"Macro 2", "M2", 0, 0, true}, {"Macro 3", "M3", 0, 0, true}, {"Macro 4", "M4", 0, 0, true},
    {"Wheel", "Wheel", 0, 0, true}, {"Volume", "Vol", 0, 60.0 / 72.0, true},
    {"Tune", "Tune", 48, 0.5, true}, {"Attack", "Atk", 0, 0.5, true}, {"Decay", "Dec", 0, 0.5, true}, {"Release", "Rel", 0, 0.5, true},
    {"Cutoff", "Cut", 0, 0.5, true}, {"Resonance", "Reso", 0, 0.5, true}, {"Drive", "Drive", 0, 0.5, true}, {"Glide", "Glide", 0, 0.5, true},
    {"Echo", "Echo", 0, 0.5, true}, {"Echo time", "EchoT", 8, 0, true}, {"Feedback", "Fdbk", 0, 0.5, true}, {"Space", "Space", 0, 0.5, true},
    {"Spring", "Spring", 0, 0.5, true}, {"Character", "Char", 0, 0.5, true}, {"Width", "Width", 0, 0.5, true}, {"Velocity", "Vel", 0, 0.5, true},
    {"Pitch bend", "Bend", 0, 0.5, false}, {"Sustain", "Sus", 1, 0, false}, {"Pressure", "Press", 0, 0, false},
  };
  return D[std::max(0, std::min(NUM_PARAMS - 1, id))];
}

// a stepped knob's index from its normalized value (the VST3 convention), and back
inline int stepIndex(double n, int steps) { return steps <= 0 ? 0 : (int)std::min<double>(steps, std::floor(std::max(0.0, n) * (steps + 1))); }
inline double stepNorm(int i, int steps) { return steps <= 0 ? 0 : (double)std::max(0, std::min(steps, i)) / steps; }

// a relative knob: 0 in the middle (with a hair of dead zone, so a host that sends 0.4999 still means "as made"),
// -1 and +1 at the ends
inline double centred(double n) { const double u = 2 * n - 1; return std::fabs(u) < 2e-3 ? 0.0 : std::max(-1.0, std::min(1.0, u)); }
// from the preset's value towards lo (turning left) or hi (turning right); a value beyond an end stays reachable
inline double towards(double v0, double lo, double hi, double u) {
  return u >= 0 ? v0 + (std::max(hi, v0) - v0) * u : v0 + (v0 - std::min(lo, v0)) * u;
}
// a macro knob: at 0 the macro sits where the preset put it (0 for every factory preset), at 1 it is fully in
inline double macroValue(double knob, double home) {
  const double k = std::max(0.0, std::min(1.0, knob));
  return k < 1e-4 ? home : home + (1 - home) * k;
}
// the last thing on the way out: untouched up to -1 dBFS, then a soft knee that never passes 0 dBFS (the preset's
// trim comes after the KROES master's own clip, so a preset made louder by the knobs could otherwise go over), and
// silence for anything that is not a number
constexpr float SAFE_KNEE = 0.89125094f;   // -1 dBFS
inline float safety(float x) {
  const float a = std::fabs(x);
  if (a <= SAFE_KNEE) return x;
  if (!(a < 1e30f)) return 0.0f;
  const float y = std::min(1.0f, SAFE_KNEE + (1 - SAFE_KNEE) * std::tanh((a - SAFE_KNEE) / (1 - SAFE_KNEE)));
  return x < 0 ? -y : y;
}
inline int tuneSemis(double n) { return stepIndex(n, 48) - 24; }
inline double volumeDb(double n) { return -60 + 72 * std::max(0.0, std::min(1.0, n)); }
inline float volumeGain(double n) { const double db = volumeDb(n); return db <= -59.9 ? 0.0f : (float)std::pow(10.0, db / 20); }

// ------------------------------------------------------------------------------------------------ the library
struct Preset {
  std::string name, category, file;
  kr::PatchPtr patch;
  double home[kr::NUM_MACROS] = {};          // where the preset puts its macros
  std::string macro[kr::NUM_MACROS];         // their names ("" when unnamed)
  bool used[kr::NUM_MACROS] = {};            // whether a macro moves anything
};

class Library {
 public:
  std::vector<Preset> all;
  std::vector<std::vector<int>> byCat;       // per category: indices into all, in the library's order
  int defaultIndex = 0;

  static Library load(const char* json, size_t n) {
    Library L;
    L.byCat.assign(categories().size(), {});
    const kr::JV doc = kr::JV::parse(std::string(json, n));
    for (const kr::JV& e : doc.elems()) {
      std::string err;
      auto p = kr::Patch::fromJson(e["patch"], &err);
      if (!p) continue;
      const auto& C = categories();
      const int c = (int)(std::find(C.begin(), C.end(), p->category) - C.begin());
      if (c >= (int)C.size()) continue;      // (a category the plug-in does not list: not in the library)
      Preset pr;
      pr.name = p->name; pr.category = p->category; pr.file = e["file"].str(); pr.patch = p;
      for (int m = 0; m < kr::NUM_MACROS; m++) {
        pr.home[m] = std::max(0.0f, std::min(1.0f, p->get(kr::kp::MACRO1 + m)));
        pr.macro[m] = p->macros[(size_t)m].name;
        for (const auto& t : p->macros[(size_t)m].targets) if (t.param >= 0) pr.used[m] = true;
        if (p->wheel == m + 1) pr.used[m] = true;
      }
      L.byCat[(size_t)c].push_back((int)L.all.size());
      L.all.push_back(std::move(pr));
    }
    const int d = L.find("bass/betonhart-bass.json");
    L.defaultIndex = d >= 0 ? d : 0;
    return L;
  }
  int find(const std::string& file) const {
    for (size_t i = 0; i < all.size(); i++) if (all[i].file == file) return (int)i;
    return -1;
  }
  int stepsOf(int id) const {
    if (id == P_CATEGORY) return (int)categories().size() - 1;
    if (id == P_PRESET) { size_t m = 1; for (const auto& c : byCat) m = std::max(m, c.size()); return (int)m - 1; }
    return def(id).steps;
  }
  // the preset the two knobs point at (a Preset value past the end of the category: its last preset)
  int at(double catNorm, double presetNorm) const {
    if (all.empty()) return -1;
    int c = stepIndex(catNorm, stepsOf(P_CATEGORY));
    for (int k = 0; k < (int)byCat.size() && byCat[(size_t)c].empty(); k++) c = (c + 1) % (int)byCat.size();
    const auto& list = byCat[(size_t)c];
    if (list.empty()) return defaultIndex;
    const int i = std::min((int)list.size() - 1, stepIndex(presetNorm, stepsOf(P_PRESET)));
    return list[(size_t)i];
  }
  // the knob values that point at a preset
  void knobsFor(int index, double& catNorm, double& presetNorm) const {
    for (size_t c = 0; c < byCat.size(); c++)
      for (size_t i = 0; i < byCat[c].size(); i++)
        if (byCat[c][i] == index) { catNorm = stepNorm((int)c, stepsOf(P_CATEGORY)); presetNorm = stepNorm((int)i, stepsOf(P_PRESET)); return; }
  }
  double defaultNorm(int id) const {
    double c = 0, p = 0; knobsFor(defaultIndex, c, p);
    return id == P_CATEGORY ? c : id == P_PRESET ? p : def(id).def;
  }
};

// ------------------------------------------------------------------------------------------------ the relative knobs
// What pages 2 and 3 do to a preset: a copy of its patch with the knobs applied (the preset itself when every knob is
// in the middle). For a kit, the voice knobs reach every piece; the rack (echo time, feedback, the master's drive) is
// the kit's own. Every change goes in as the KROES panel makes it (setFromControl): a macro that sets the same
// parameter has its range moved along, so a knob still works on a parameter a macro drives.
inline bool neutral(const double* n) {
  if (tuneSemis(n[P_TUNE]) != 0 || stepIndex(n[P_ECHOTIME], 8) != 0) return false;
  for (int id = FIRST_TWEAK; id <= LAST_TWEAK; id++)
    if (id != P_TUNE && id != P_ECHOTIME && centred(n[id]) != 0) return false;
  return true;
}

inline void tweakVoice(kr::Patch& p, const double* n) {
  using namespace kr::kp;
  auto u = [&](int id) { return centred(n[id]); };
  if (const int t = tuneSemis(n[P_TUNE])) p.setFromControl(PLAY_TUNE, p.get(PLAY_TUNE) + (float)t);
  if (const double x = u(P_ATTACK)) {
    // longer or shorter; turning right also adds up to 1.5 s, so a sound that starts at once can be faded in
    p.setFromControl(AMP_ATTACK, (float)(p.get(AMP_ATTACK) * std::exp2(4 * x) + (x > 0 ? 1.5 * x * x : 0)));
  }
  if (const double x = u(P_DECAY)) {
    // every decay of the sound, 8 times shorter to 8 times longer, and a one-shot note's length with them
    const float f = (float)std::exp2(3 * x);
    for (int id : {AMP_DECAY, MOD1_DECAY, MOD2_DECAY, OSC1_DECAY, OSC2_DECAY, NOISE1_DECAY, NOISE2_DECAY, CLICK_DECAY, CLICK_TAIL, RES_DECAY, FILTER_LPG})
      p.setFromControl(id, p.get(id) * f);
    if ((int)p.get(PLAY_TRIGGER) == kr::TR_ONESHOT) p.setFromControl(PLAY_LENGTH, p.get(PLAY_LENGTH) * f);
  }
  if (const double x = u(P_RELEASE)) {
    const float f = (float)std::exp2(3 * x);
    for (int id : {AMP_RELEASE, MOD1_RELEASE, MOD2_RELEASE}) p.setFromControl(id, p.get(id) * f);
  }
  if (const double x = u(P_CUTOFF)) {
    if (p.get(FILTER_ON) > 0.5f) p.setFromControl(FILTER_FREQ, (float)(p.get(FILTER_FREQ) * std::exp2(5 * x)));
    else if (x < 0) {   // a sound without a filter gets a plain 12 dB low-pass, open at the middle
      p.setFromControl(FILTER_ON, 1); p.setFromControl(FILTER_TYPE, kr::F_CLEAN); p.setFromControl(FILTER_MODE, kr::FM_LP); p.setFromControl(FILTER_SLOPE, 0);
      p.setFromControl(FILTER_FREQ, (float)(20000 * std::exp2(10 * x))); p.setFromControl(FILTER_Q, 0.707f);
      for (int id : {FILTER_ENV, FILTER_KEY, FILTER_VEL, FILTER_RAND, FILTER_GAIN}) p.setFromControl(id, 0);
    }
  }
  if (const double x = u(P_RESO)) {
    if (p.get(FILTER_ON) > 0.5f) {
      if ((int)p.get(FILTER_TYPE) == kr::F_CLEAN) { const double q0 = p.get(FILTER_Q); p.setFromControl(FILTER_Q, (float)(x >= 0 ? q0 + (std::max(12.0, q0) - q0) * x : q0 * std::exp2(2.5 * x))); }
      else p.setFromControl(FILTER_RES, (float)towards(p.get(FILTER_RES), 0, 0.95, x));
    }
  }
  if (const double x = u(P_DRIVE)) if (p.get(DRIVE_ON) > 0.5f) p.setFromControl(DRIVE_AMT, (float)towards(p.get(DRIVE_AMT), 0, 1, x));
  if (const double x = u(P_GLIDE)) p.setFromControl(PLAY_GLIDE, (float)towards(p.get(PLAY_GLIDE), 0, 1.0, x));
  if (const double x = u(P_ECHO)) p.setFromControl(OUT_ECHO, (float)towards(p.get(OUT_ECHO), 0, 1.0, x));
  if (const double x = u(P_SPACE)) p.setFromControl(OUT_SPACE, (float)towards(p.get(OUT_SPACE), 0, 1.0, x));
  if (const double x = u(P_SPRING)) p.setFromControl(OUT_SPRING, (float)towards(p.get(OUT_SPRING), 0, 1.0, x));
  if (const double x = u(P_CHAR)) p.setFromControl(OUT_CHAR, (float)towards(p.get(OUT_CHAR), 0, 1.0, x));
  if (const double x = u(P_WIDTH)) p.setFromControl(OUT_WIDTH, (float)towards(p.get(OUT_WIDTH), 0, 1.0, x));
  if (const double x = u(P_VELOCITY)) p.setFromControl(AMP_VEL, (float)towards(p.get(AMP_VEL), 0, 1.0, x));
}
inline void tweakRack(kr::Patch& p, const double* n) {
  using namespace kr::kp;
  if (const int et = stepIndex(n[P_ECHOTIME], 8)) { p.setFromControl(ECHO_SYNC, 1); p.setFromControl(ECHO_BEATS, (float)echoTimeBeats(et)); }
  if (const double x = centred(n[P_FEEDBACK])) p.setFromControl(ECHO_FB, (float)towards(p.get(ECHO_FB), 0, 1.05, x));
  if (const double x = centred(n[P_DRIVE])) p.setFromControl(MASTER_DRIVE, (float)towards(p.get(MASTER_DRIVE), 0, 1, x));
}
// n: every knob's normalized value (indexed by ParamId)
inline kr::PatchPtr applyTweaks(const kr::PatchPtr& base, const double* n) {
  if (!base || neutral(n)) return base;
  auto top = std::make_shared<kr::Patch>(*base);
  tweakVoice(*top, n);
  tweakRack(*top, n);
  for (auto& k : top->kit)
    if (k.patch) { auto q = std::make_shared<kr::Patch>(*k.patch); tweakVoice(*q, n); k.patch = q; }
  return top;
}

// ------------------------------------------------------------------------------------------------ the knobs' text
inline std::string pct(double x) { char b[16]; std::snprintf(b, sizeof b, "%d%%", (int)std::lround(x * 100)); return b; }
inline std::string signedPct(double u) {
  if (u == 0) return "preset";
  char b[16]; std::snprintf(b, sizeof b, "%+d%%", (int)std::lround(u * 100)); return b;
}
// preset: the preset the Category and Preset knobs point at (the macros' names and positions are its own)
inline std::string valueText(const Library& L, int id, double n, int preset) {
  char b[64];
  switch (id) {
    case P_CATEGORY: return categories()[(size_t)stepIndex(n, L.stepsOf(P_CATEGORY))];
    case P_PRESET: return preset >= 0 ? L.all[(size_t)preset].name : std::string("-");
    case P_MACRO1: case P_MACRO2: case P_MACRO3: case P_MACRO4: {
      const int m = id - P_MACRO1;
      if (preset < 0 || !L.all[(size_t)preset].used[m]) return "-";
      const Preset& p = L.all[(size_t)preset];
      return (p.macro[m].empty() ? std::string("Macro ") + std::to_string(m + 1) : p.macro[m]) + " " + pct(macroValue(n, p.home[m]));
    }
    case P_WHEEL: case P_PRESSURE: return pct(n);
    case P_VOLUME: { const double db = volumeDb(n); if (db <= -59.9) return "off"; std::snprintf(b, sizeof b, "%+.1f dB", std::fabs(db) < 0.05 ? 0.0 : db); return b; }
    case P_TUNE: { const int t = tuneSemis(n); std::snprintf(b, sizeof b, t ? "%+d st" : "0 st", t); return b; }
    case P_CUTOFF: { const double u = centred(n); if (u == 0) return "preset"; std::snprintf(b, sizeof b, "%+.1f oct", 5 * u); return b; }
    case P_ECHOTIME: return echoTimeName(stepIndex(n, 8));
    case P_BEND: { std::snprintf(b, sizeof b, "%+d", (int)std::lround((2 * n - 1) * 100)); return b; }
    case P_SUSTAIN: return stepIndex(n, 1) ? "on" : "off";
    default: return signedPct(centred(n));
  }
}

// ------------------------------------------------------------------------------------------------ typed values
// What a host does when the user types a value: the text read back into a knob value. A stepped knob takes any of its
// texts (a preset by its name, in the category the Category knob shows); the others take their number ("+40%",
// "-3 dB", "+1.5 oct", "Tone 62%"), and "preset" puts a relative knob in the middle.
inline std::string lower(std::string s) { for (char& c : s) c = (char)std::tolower((unsigned char)c); return s; }
inline std::string trimmed(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace((unsigned char)s[a])) a++;
  while (b > a && std::isspace((unsigned char)s[b - 1])) b--;
  return s.substr(a, b - a);
}
inline bool lastNumber(const std::string& s, double& x) {   // the last number in the text, with its sign
  bool found = false;
  for (size_t i = 0; i < s.size(); i++) {
    const bool start = std::isdigit((unsigned char)s[i]) || ((s[i] == '-' || s[i] == '+' || s[i] == '.') && i + 1 < s.size() && (std::isdigit((unsigned char)s[i + 1]) || s[i + 1] == '.'));
    if (!start) continue;
    char* end = nullptr;
    const double v = std::strtod(s.c_str() + i, &end);
    if (end && end > s.c_str() + i) { x = v; found = true; i = (size_t)(end - s.c_str()) - 1; }
  }
  return found;
}
inline bool parseText(const Library& L, int id, const std::string& in, double catNorm, int preset, double& n) {
  const std::string s = lower(trimmed(in));
  const int steps = L.stepsOf(id);
  auto clamp01 = [](double v) { return std::max(0.0, std::min(1.0, v)); };
  if (steps > 0) {
    for (int i = 0; i <= steps; i++) {
      const double v = stepNorm(i, steps);
      if (lower(valueText(L, id, v, id == P_PRESET ? L.at(catNorm, v) : preset)) == s) { n = v; return true; }
    }
    double x = 0;
    if (id == P_TUNE && lastNumber(s, x)) { n = stepNorm((int)std::lround(std::max(-24.0, std::min(24.0, x))) + 24, 48); return true; }
    return false;
  }
  double x = 0;
  const bool num = lastNumber(s, x);
  switch (id) {
    case P_VOLUME: if (s == "off") { n = 0; return true; } if (!num) return false; n = clamp01((x + 60) / 72); return true;
    case P_WHEEL: case P_PRESSURE: if (!num) return false; n = clamp01(x / 100); return true;
    case P_BEND: if (!num) return false; n = clamp01((x / 100 + 1) / 2); return true;
    case P_MACRO1: case P_MACRO2: case P_MACRO3: case P_MACRO4: {
      if (s == "-") { n = 0; return true; }   // (a macro the preset does not use)
      if (!num || preset < 0) return false;
      const double home = L.all[(size_t)preset].home[id - P_MACRO1], m = clamp01(x / 100);
      n = home < 1 ? clamp01((m - home) / (1 - home)) : 0; return true;
    }
    case P_CUTOFF: if (s == "preset") { n = 0.5; return true; } if (!num) return false; n = clamp01((x / 5 + 1) / 2); return true;
    default: if (s == "preset") { n = 0.5; return true; } if (!num) return false; n = clamp01((x / 100 + 1) / 2); return true;
  }
}

}  // namespace kl
