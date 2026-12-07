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
// A message sent from process() is silently DISCARDED by the host's
// connection proxy (PORTING-GUIDE section 7). So the controller asks on
// the editor's timer and the processor answers from notify(), both on the
// UI thread - SpyBand's meter does the same.
//
// The one exchange: WHICH PRESET THE PROCESSOR IS PLAYING. Automation of
// the Preset parameter reaches the processor, but many VST3 hosts never
// tell the controller, so the panel's preset name stayed put while the
// sound changed (2026-11-29). The controller acts only when the answer
// CHANGES, so a preset just picked on the panel, which the processor has
// not seen yet, is never pulled back by a stale answer.
//------------------------------------------------------------------------
static const char* const kProgramRequestMessage = "VocalProcessorProgramRequest";
static const char* const kProgramMessage        = "VocalProcessorProgram";
static const char* const kProgramAttribute      = "Index";

//------------------------------------------------------------------------
// A PRESET PICKED ON THE PANEL, controller -> processor (added 7 Dec 2026).
// Sent alongside the kProgram edit, because Ableton Live never delivers
// that edit to the processor - see PresetHandoff.h. Same attribute name
// as kProgramMessage.
//------------------------------------------------------------------------
static const char* const kPresetPickMessage = "VocalProcessorPresetPick";

//------------------------------------------------------------------------
// THE SPEAKER IR, controller -> processor, once per load. The editor reads
// the file; the controller sends the IR in its session form (serialiseIr,
// SpeakerIr.h) as one binary attribute, and keeps a copy for the panel's
// name and response screen. An empty attribute clears the IR. The
// processor builds the kernel on the UI thread and hands it to the audio
// thread by pointer (see Processor::publishIr).
//------------------------------------------------------------------------
static const char* const kIrMessage   = "VocalProcessorSpeakerIr";
static const char* const kIrAttribute = "Ir";

//------------------------------------------------------------------------
// THE AUDIO SETTINGS, processor -> controller, for the About box (added
// 5 Dec 2026, as WornVinyl's). Sent from setActive (UI thread), when the
// host has just set them. The controller keeps them.
//------------------------------------------------------------------------
static const char* const kAudioSettingsMessage = "VocalProcessorAudioSettings";
static const char* const kSampleRateAttribute  = "sampleRate";
static const char* const kMaxBlockAttribute    = "maxBlock";
static const char* const kSampleBitsAttribute  = "sampleBits";
static const char* const kProcessModeAttribute = "processMode";
static const char* const kChannelsAttribute    = "channels";

} // namespace VocalProcessor
