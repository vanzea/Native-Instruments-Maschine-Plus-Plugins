// midi_cc.h - one fixed list of MIDI controllers, the same for every instrument of the set.
//
// A VST3 plug-in never sees a MIDI controller (CC) itself. It tells the host which parameter belongs to which
// controller (IMidiMapping), and the host then moves that parameter. Here the place of a knob decides its number:
// page 1 has CC 12 to 19, page 2 CC 20 to 27, and so on, eight per page, for ten pages. In a plug-in with more pages
// than that, the last two groups (CC 102 to 117) go to the two pages that are most useful while playing.
//
// The gaps are on purpose. Left out are the numbers that keyboards use for something else: 0 and 32 (bank),
// 1 to 11 (wheel, breath, volume, pan, expression), 33 to 39 (their fine halves), 64 to 69 (pedals), 96 to 101
// (data entry) and 120 and up (all notes off and such).
#pragma once
#include "public.sdk/source/vst/vstparameters.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstmidicontrollers.h"

namespace midicc {
static const int kPages = 10;
static const int kFirst[kPages] = {12, 20, 40, 48, 56, 70, 78, 86, 102, 110};      // CC of the first knob of each page

// The place of the knob for a controller, counted from 0 in the order in which the host shows them; -1 = none.
// ninth and tenth: the pages for the last two groups, counted from 1
inline int placeOf (int cc, int ninth = 9, int tenth = 10)
{
    for (int p = 0; p < kPages; p++) if (cc >= kFirst[p] && cc < kFirst[p] + 8) return ((p == 8 ? ninth : p == 9 ? tenth : p + 1) - 1) * 8 + cc - kFirst[p];
    return -1;
}

// The answer to IMidiMapping: every MIDI channel does the same. Empty places ("-"), and values that are only for
// reading or can't be automated, have no controller.
inline Steinberg::tresult find (Steinberg::Vst::ParameterContainer& parameters, Steinberg::int32 bus, int cc, Steinberg::Vst::ParamID& id, int ninth = 9, int tenth = 10)
{
    using namespace Steinberg; using namespace Steinberg::Vst;
    const int place = bus == 0 ? placeOf (cc, ninth, tenth) : -1;
    if (place < 0 || place >= parameters.getParameterCount ()) return kResultFalse;
    Parameter* p = parameters.getParameterByIndex (place);
    if (!p) return kResultFalse;
    const ParameterInfo& info = p->getInfo ();
    if (!(info.flags & ParameterInfo::kCanAutomate) || (info.flags & ParameterInfo::kIsReadOnly) || info.title[0] == '-' || info.title[0] == 0) return kResultFalse;
    id = info.id; return kResultTrue;
}
}
