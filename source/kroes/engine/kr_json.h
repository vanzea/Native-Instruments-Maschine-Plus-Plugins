// KROES - a small JSON value, parser and writer (patches, kits and the factory library are JSON).
#pragma once
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace kr {

class JV {
 public:
  enum Kind { Null, Bool, Num, Str, Arr, Obj };
  JV() = default;
  JV(double x) : kind_(Num), num_(x) {}
  JV(int x) : kind_(Num), num_(x) {}
  JV(bool b) : kind_(Bool), num_(b ? 1 : 0) {}
  JV(const char* s) : kind_(Str), str_(s) {}
  JV(std::string s) : kind_(Str), str_(std::move(s)) {}
  static JV array() { JV v; v.kind_ = Arr; return v; }
  static JV object() { JV v; v.kind_ = Obj; return v; }

  Kind kind() const { return kind_; }
  bool isNull() const { return kind_ == Null; }
  bool isNum() const { return kind_ == Num; }
  bool isStr() const { return kind_ == Str; }
  bool isArr() const { return kind_ == Arr; }
  bool isObj() const { return kind_ == Obj; }
  bool isBool() const { return kind_ == Bool; }
  double num() const { return kind_ == Num || kind_ == Bool ? num_ : 0; }
  const std::string& str() const { static const std::string e; return kind_ == Str ? str_ : e; }
  // JS truthiness
  bool truthy() const {
    switch (kind_) {
      case Null: return false;
      case Bool: case Num: return num_ != 0 && num_ == num_;
      case Str: return !str_.empty();
      default: return true;
    }
  }
  // objects
  bool has(const std::string& k) const { return kind_ == Obj && obj_.count(k) && !obj_.at(k).isNull(); }
  const JV& operator[](const std::string& k) const { static const JV nul; if (kind_ != Obj) return nul; auto it = obj_.find(k); return it == obj_.end() ? nul : it->second; }
  JV& set(const std::string& k, JV v) { kind_ = Obj; return obj_[k] = std::move(v); }
  const std::map<std::string, JV>& items() const { return obj_; }
  // arrays
  size_t size() const { return kind_ == Arr ? arr_.size() : kind_ == Obj ? obj_.size() : 0; }
  const JV& operator[](size_t i) const { static const JV nul; return kind_ == Arr && i < arr_.size() ? arr_[i] : nul; }
  void push(JV v) { kind_ = Arr; arr_.push_back(std::move(v)); }
  const std::vector<JV>& elems() const { return arr_; }

  // a number field with JS defaults: n("v") is e.v (NaN when missing), o("pan", 0) is (e.pan || 0)
  double n(const std::string& k) const { const JV& v = (*this)[k]; return v.isNum() || v.kind_ == Bool ? v.num_ : std::numeric_limits<double>::quiet_NaN(); }
  double o(const std::string& k, double d) const { const JV& v = (*this)[k]; return v.truthy() && (v.isNum() || v.kind_ == Bool) ? v.num_ : d; }
  bool t(const std::string& k) const { return (*this)[k].truthy(); }

  static JV parse(const std::string& s) { size_t i = 0; JV v = parseValue(s, i); return v; }

  // JSON text (numbers with 17 significant digits, which read back to the same double)
  std::string dump() const { std::string o; dumpTo(o); return o; }
  // the shortest decimal that reads back as exactly this number
  static std::string shortest(double x) {
    char b[40];
    for (int prec = 15; prec <= 17; prec++) { snprintf(b, sizeof b, "%.*g", prec, x); if (std::strtod(b, nullptr) == x) break; }
    return b;
  }
  void dumpTo(std::string& o) const {
    switch (kind_) {
      case Null: o += "null"; break;
      case Bool: o += num_ ? "true" : "false"; break;
      case Num: { if (!(num_ == num_) || num_ == HUGE_VAL || num_ == -HUGE_VAL) { o += "null"; break; } o += shortest(num_); break; }
      case Str: dumpStr(o, str_); break;
      case Arr: o += '['; for (size_t i = 0; i < arr_.size(); i++) { if (i) o += ','; arr_[i].dumpTo(o); } o += ']'; break;
      case Obj: { o += '{'; bool first = true; for (const auto& kv : obj_) { if (!first) o += ','; first = false; dumpStr(o, kv.first); o += ':'; kv.second.dumpTo(o); } o += '}'; break; }
    }
  }
  // indented JSON for files people read: short arrays of numbers stay on one line
  std::string pretty(int ind = 0) const {
    std::string o, pad(ind + 2, ' '), end(ind, ' ');
    if (kind_ == Arr) {
      bool flat = true; for (const JV& v : arr_) if (v.isArr() || v.isObj()) flat = false;
      if (flat || arr_.empty()) { dumpTo(o); return o; }
      o += "[\n"; for (size_t i = 0; i < arr_.size(); i++) { o += pad; o += arr_[i].pretty(ind + 2); if (i + 1 < arr_.size()) o += ','; o += '\n'; } o += end + "]"; return o;
    }
    if (kind_ == Obj) {
      if (obj_.empty()) return "{}";
      o += "{\n"; size_t i = 0;
      for (const auto& kv : obj_) { o += pad; dumpStr(o, kv.first); o += ": "; o += kv.second.pretty(ind + 2); if (++i < obj_.size()) o += ','; o += '\n'; }
      o += end + "}"; return o;
    }
    if (kind_ == Num) { char b[40]; snprintf(b, sizeof b, "%.9g", num_); if (!(num_ == num_)) return "null"; return b; }
    dumpTo(o); return o;
  }
  static void dumpStr(std::string& o, const std::string& s) {
    o += '"';
    for (unsigned char c : s) {
      if (c == '"' || c == '\\') { o += '\\'; o += (char)c; }
      else if (c < 0x20) { char b[8]; snprintf(b, sizeof b, "\\u%04x", c); o += b; }
      else o += (char)c;
    }
    o += '"';
  }

 private:
  static void ws(const std::string& s, size_t& i) { while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) i++; }
  static JV parseValue(const std::string& s, size_t& i) {
    ws(s, i);
    if (i >= s.size()) throw std::runtime_error("json: unexpected end");
    const char c = s[i];
    if (c == '{') {
      JV o = object(); i++; ws(s, i);
      if (s[i] == '}') { i++; return o; }
      for (;;) {
        ws(s, i); std::string k = parseString(s, i); ws(s, i);
        if (s[i] != ':') throw std::runtime_error("json: expected :"); i++;
        o.obj_[k] = parseValue(s, i); ws(s, i);
        if (s[i] == ',') { i++; continue; }
        if (s[i] == '}') { i++; return o; }
        throw std::runtime_error("json: expected , or }");
      }
    }
    if (c == '[') {
      JV a = array(); i++; ws(s, i);
      if (s[i] == ']') { i++; return a; }
      for (;;) {
        a.arr_.push_back(parseValue(s, i)); ws(s, i);
        if (s[i] == ',') { i++; continue; }
        if (s[i] == ']') { i++; return a; }
        throw std::runtime_error("json: expected , or ]");
      }
    }
    if (c == '"') return JV(parseString(s, i));
    if (s.compare(i, 4, "true") == 0) { i += 4; return JV(true); }
    if (s.compare(i, 5, "false") == 0) { i += 5; return JV(false); }
    if (s.compare(i, 4, "null") == 0) { i += 4; return JV(); }
    char* end = nullptr; const double x = std::strtod(s.c_str() + i, &end);
    if (end == s.c_str() + i) throw std::runtime_error("json: bad value");
    i = (size_t)(end - s.c_str());
    return JV(x);
  }
  static std::string parseString(const std::string& s, size_t& i) {
    if (s[i] != '"') throw std::runtime_error("json: expected string");
    i++; std::string out;
    while (i < s.size() && s[i] != '"') {
      if (s[i] == '\\') {
        i++; const char e = s[i++];
        if (e == 'n') out += '\n'; else if (e == 't') out += '\t'; else if (e == 'r') out += '\r'; else if (e == 'b') out += '\b'; else if (e == 'f') out += '\f';
        else if (e == 'u') { const unsigned cp = (unsigned)std::stoul(s.substr(i, 4), nullptr, 16); i += 4;
          if (cp < 0x80) out += (char)cp; else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 63)); }
          else { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); } }
        else out += e;
      } else out += s[i++];
    }
    i++;
    return out;
  }
  Kind kind_ = Null;
  double num_ = 0;
  std::string str_;
  std::vector<JV> arr_;
  std::map<std::string, JV> obj_;
};

}  // namespace kr
