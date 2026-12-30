// Veldwerk engine for the browser: the plug-in's engine (src/veldwerk_engine.h), unchanged, compiled to
// WebAssembly. Knob values are the plug-in's normalized values (0..1) and are converted exactly as in
// src/veldwerk_plugin.cpp (applyParams), so a knob setting here means the same as on the Maschine+.
#define VELDWERK_INSPECT 1
#include "../src/veldwerk_engine.h"

#define EXPORT(name) extern "C" __attribute__ ((export_name (#name)))

static veldwerk::Engine* E = nullptr;
static float outL[1024], outR[1024], stateBuf[16], srcBuf[4 * 32];
static double val[17] = {0.0, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.5, 0.46468, 0.5, 0.3, 0.35, 0.5, 0.55, 0.0, 0.0, 0.5};

static void apply () {   // the same as applyParams () in src/veldwerk_plugin.cpp
    veldwerk::Params& p = E->p;
    p.scene = std::min (veldwerk::kScenes - 1, std::max (0, (int)std::lround (val[0] * (veldwerk::kScenes - 1))));
    p.wind = (float)val[1]; p.rain = (float)val[2]; p.water = (float)val[3];
    p.life = (float)val[4]; p.human = (float)val[5]; p.space = (float)val[6]; p.width = (float)val[7];
    p.mic = (float)(2.0 * std::pow (100.0, val[8]) / 100.0);   // 2 cm .. 2 m, as micCm () in the plug-in
    p.distance = (float)val[9]; p.drift = (float)val[10]; p.hiss = (float)val[11];
    p.tone = (float)val[12]; p.gain = (float)val[13];
    p.seed = 1 + (int)std::lround (val[14] * 127.0);
    p.transport = val[15] > 0.5;
    p.busy = (float)val[16];
}
EXPORT (vw_init) void vw_init (float sr) { if (!E) E = new veldwerk::Engine; E->setSampleRate (sr); apply (); }
EXPORT (vw_set) void vw_set (int id, double v) { if (id >= 0 && id < 17) { val[id] = v < 0 ? 0 : (v > 1 ? 1 : v); if (E) apply (); } }
EXPORT (vw_note) void vw_note (int note, float vel, int offset) { if (E) E->noteOn (note, vel, offset); }
EXPORT (vw_process) void vw_process (int n, int playing) { if (E && n > 0 && n <= 1024) E->process (outL, outR, n, playing != 0); }
EXPORT (vw_left) float* vw_left () { return outL; }
EXPORT (vw_right) float* vw_right () { return outR; }
EXPORT (vw_state) float* vw_state () { if (E) E->inspectState (stateBuf); return stateBuf; }
EXPORT (vw_sources) int vw_sources () { return E ? E->inspectSources (srcBuf, 32) : 0; }
EXPORT (vw_source_buf) float* vw_source_buf () { return srcBuf; }
EXPORT (vw_log_count) int vw_log_count () { return E ? E->evCount : 0; }
EXPORT (vw_log_entry) float vw_log_entry (int i, int field) {   // field 0 time, 1 kind, 2 azimuth, 3 distance
    if (!E || i < 0 || i >= E->evCount || i < E->evCount - 32) return -1;
    const auto& e = E->evlog[i & 31];
    return field == 0 ? (float)e.t : field == 1 ? (float)e.kind : field == 2 ? e.az : e.dist;
}
