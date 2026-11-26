//------------------------------------------------------------------------
// VocalProcessor - class UIDs and other permanent identifiers
//
// These UIDs were freshly generated for this plug-in. NEVER CHANGE THEM
// once a build has been shipped: hosts store them in the project file, so
// a changed UID means every existing session silently loses the plug-in.
// The same goes for the AU codes in resource/au-info.plist (aufx VoPr
// AECo) and the bundle identifiers in CMakeLists.txt.
//------------------------------------------------------------------------

#pragma once

#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/vst/vsttypes.h"

namespace VocalProcessor {

static const Steinberg::FUID kProcessorUID  (0x34307FD1, 0x3E266E97, 0xD52ADBE2, 0x433BE457);
static const Steinberg::FUID kControllerUID (0x339A509B, 0x5E40BA8F, 0xC11FC826, 0xC4B99CA0);

/** The factory presets' program list. The AU wrapper finds the presets
    through it: the root unit names this list, and the one parameter in
    the root unit with kIsProgramChange (kProgram, 1001) selects from it. */
constexpr Steinberg::Vst::ProgramListID kPresetListId = 1;

// The plug-in category is declared once, in VocalProcessorEntry.cpp.

//------------------------------------------------------------------------
// Processor <-> controller messages
//
// There are none yet. When the editor arrives and wants meters, remember:
// a message sent from process() is silently DISCARDED by the host's
// connection proxy (PORTING-GUIDE section 7). Anything the DSP produces
// per block goes out through data.outputParameterChanges, or the
// controller asks on a timer and the processor answers from notify(),
// both of which are UI-thread - SpyBand's meter does the latter.
//------------------------------------------------------------------------

} // namespace VocalProcessor
