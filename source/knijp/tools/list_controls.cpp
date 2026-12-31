// Prints every compressor type's controls and the presets as JSON, for the manual. Nothing is typed by hand.
// Copyright (C) 2026 Jeroen van Zutphen. Licence: GPL-3.0.
#include "knijp_model.h"
#include <cstdio>
using namespace knijp;
static std::string esc (const std::string& s) { std::string o; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; o += c; } return o; }
int main ()
{
    auto slots = fcdsp::modeSlots (); auto rows = fcmp::factory::factoryRows (); printf ("[");
    for (size_t t = 0; t < slots.size (); t++) {
        auto& d = *slots[t].entry->desc; fcdsp::RawParams r; r.modeSlot = slots[t].slot; r.budget = fcdsp::LookaheadBudget::ms20;
        for (int i = 0; i < kNumEngine; i++) r.v[(size_t)i] = fcdsp::kHostParams[(size_t)i].def; fcdsp::modeDefaults (d, r); fcdsp::ParamView v; fcdsp::resolveView (d, r, v);
        printf ("%s{\"type\":\"%s\",\"c\":[", t ? ",\n" : "", esc (std::string (d.name)).c_str ()); bool first = true;
        for (int id : kOrder) { if (id >= kNumEngine) continue; auto& s = *v.spec[(size_t)id]; char b[80]; std::string text;
            auto at = [&] (float plain) { fcdsp::formatHost (*slots[t].entry, r, (Pid)id, plain, b, 80); return plainText (b); };
            std::string kind = movable (s) ? "live" : s.kind == fcdsp::Kind::notApplicable ? "none" : "fixed";
            if (s.kind == fcdsp::Kind::stepped) { if (s.steps.size () > 9) text = at (s.steps.front ().plain) + " to " + at (s.steps.back ().plain) + ", " + std::to_string (s.steps.size ()) + " steps"; else for (auto& x : s.steps) text += (text.empty () ? "" : " | ") + at (x.plain); }
            else if (movable (s)) { text = at (knobToPlain ((Pid)id, s, 0)) + " to " + at (knobToPlain ((Pid)id, s, 1)); }
            else if (kind == "fixed") { fcdsp::formatValue (v, (Pid)id, b, 80); text = plainText (b); }
            fcdsp::formatValue (v, (Pid)id, b, 80);
            printf ("%s{\"id\":%d,\"knob\":\"%s\",\"kind\":\"%s\",\"text\":\"%s\",\"def\":\"%s\",\"label\":\"%s\",\"var\":%s}", first ? "" : ",", id, kNames[id], kind.c_str (), esc (text).c_str (), esc (plainText (b)).c_str (), s.label ? esc (plainText (s.label)).c_str () : "", d.params[(Pid)id].variants.empty () ? "false" : "true"); first = false; }
        printf ("],\"p\":["); first = true; for (auto& row : rows) if (slots[t].key == row.modeKey) { printf ("%s[\"%s\",\"%s\",\"%s\"]", first ? "" : ",", esc (row.name).c_str (), row.category, esc (plainText (row.notes)).c_str ()); first = false; }
        printf ("]}");
    }
    printf ("]\n");
}
