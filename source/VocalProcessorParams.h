//------------------------------------------------------------------------
// VocalProcessor - the parameter table
//
// One fixed chain of twelve blocks plus a noise layer. There is no effect
// mode anywhere: telephone, loud hailer, the radios and the rest are
// factory presets, which is to say stored values for these parameters.
//
// Every parameter carries three ranges, as in the SpaceDub, ForTran and
// SpyBand ports:
//   * VST3 normalised, 0..1, which is what the host works in;
//   * "plain", what the user sees - Hz, dB, ms, %;
//   * "internal", what the DSP is handed, via toInternal().
// For this plug-in internal == plain everywhere EXCEPT percentages, which
// reach the DSP as fractions (0..100 % -> 0..1, -100..+100 % -> -1..+1).
// That is the only conversion; it is in the table rather than scattered
// through the DSP as "* 0.01".
//
// Frequencies and times have a LOG taper (normalised is linear in octaves
// or decades), so toPlain/toNormalized are not a straight line. The
// controller therefore cannot use the SDK's RangeParameter, which assumes
// one; it uses TableParameter, which asks this table.
//
// THE DEFAULT OF EVERY PARAMETER IS ITS NEUTRAL VALUE, so the default
// patch is a bit-identical pass-through. tests/DspTests.cpp holds it to
// that.
//
// No SDK header: the DSP and the tests include this file.
//------------------------------------------------------------------------

#pragma once

#include <cstddef>
#include <cstdint>

namespace VocalProcessor {

using ParamID = std::uint32_t;

//------------------------------------------------------------------------
// APPEND, NEVER INSERT. Hosts store parameter values against these ids; an
// id that moves loads a saved project's value into the wrong control.
// 0-61 are the design's chain, 62-70 the additions from its emulation
// check, 71-72 the second ("robot") vocoder mode, 73-74 the megaphone's
// feedback howl, 75 the speaker's impulse-response mode.
//------------------------------------------------------------------------
enum Param : ParamID
{
	// Input
	kInputGain = 0,

	// Pre-filter
	kLowCut,            // 1
	kLowCutSlope,       // 2
	kHighCut,           // 3
	kHighCutSlope,      // 4
	kCornerResonance,   // 5
	kHonkFreq,          // 6
	kHonkGain,          // 7
	kHonkQ,             // 8

	// Leveller
	kThreshold,         // 9
	kRatio,             // 10
	kAttack,            // 11
	kRelease,           // 12

	// Drive
	kDrive,             // 13
	kCurve,             // 14
	kBias,              // 15

	// Modulator
	kCarrierFreq,       // 16
	kModDepth,          // 17
	kAmRing,            // 18
	kCarrierShape,      // 19
	kFreqShift,         // 20

	// Codec
	kCodecRate,         // 21
	kAntiAlias,         // 22
	kBits,              // 23
	kCompanding,        // 24

	// Transmission
	kFadeDepth,         // 25
	kFadeRate,          // 26
	kDropouts,          // 27
	kDropoutLength,     // 28
	kWobbleDepth,       // 29
	kWobbleRate,        // 30

	// Noise & squelch
	kHissLevel,         // 31
	kHissColour,        // 32
	kHumLevel,          // 33
	kHumMains,          // 34
	kHumBuzz,           // 35
	kCrackleDensity,    // 36
	kCrackleLevel,      // 37
	kWhistleLevel,      // 38
	kWhistleFreq,       // 39
	kWhistleDrift,      // 40
	kNoiseFollow,       // 41
	kSquelchTail,       // 42
	kTailLevel,         // 43
	kBeepLevel,         // 44
	kBeepPitch,         // 45
	kBeepWhen,          // 46

	// Speaker
	kSpeakerAmount,     // 47
	kSpeakerSize,       // 48
	kSpeakerBox,        // 49
	kHornLength,        // 50
	kHornFeedback,      // 51
	kRattle,            // 52

	// Post-filter
	kPostLowCut,        // 53
	kPostHighCut,       // 54

	// Space
	kEchoTime,          // 55
	kEchoFeedback,      // 56
	kEchoLevel,         // 57
	kRoom,              // 58

	// Output
	kWidth,             // 59
	kMix,               // 60
	kOutputTrim,        // 61

	//--------------------------------------------------------------------
	// The additions from the design's emulation check. Appended.
	//--------------------------------------------------------------------
	kDriveSag,          // 62
	kDriveTilt,         // 63
	kFadeSelectivity,   // 64
	kDropoutFill,       // 65
	kWhistleKeying,     // 66
	kSpeakerModes,      // 67
	kVocoderAmount,     // 68
	kVocoderFrame,      // 69
	kVocoderOrder,      // 70

	//--------------------------------------------------------------------
	// The SpyBand-style filter-bank vocoder as a second codec mode.
	//--------------------------------------------------------------------
	kVocoderMode,       // 71
	kRobotPitch,        // 72

	//--------------------------------------------------------------------
	// The megaphone's feedback howl: the horn heard by its own mic.
	//--------------------------------------------------------------------
	kHowl,              // 73
	kHowlPitch,         // 74

	//--------------------------------------------------------------------
	// The speaker: its modelled cone and box, or a loaded impulse
	// response (the IR itself is in the state, not a parameter).
	//--------------------------------------------------------------------
	kSpeakerType,       // 75

	kNumParams
};

/** The VST3 bypass. 1000 is the convention, and it is far past the end of
    kParams - so RANGE-CHECK every id before indexing the table. */
constexpr ParamID kBypass = 1000;

/** The factory-preset selector (a program-change parameter, so hosts and
    the AU wrapper list the presets in their own menus). Also past the end
    of the table. */
constexpr ParamID kProgram = 1001;

//------------------------------------------------------------------------
enum class ParamType { Float, Enum, Int, Bool };
enum class Taper { Linear, Log };

//------------------------------------------------------------------------
struct ParamDef
{
	ParamID     id;
	const char* title;          // never null - see the controller
	const char* units;          // never null; "" for none
	ParamType   type;
	Taper       taper;
	double      plainMin;
	double      plainMax;
	double      plainDefault;   // the NEUTRAL value
	double      internalMin;    // what the DSP is handed at plainMin ..
	double      internalMax;    // .. and at plainMax (linear in plain)
	const char* const* names;   // Enum / Bool display strings, else null
	int         stepCount;      // 0 = continuous
	const char* offText;        // shown at plainMin (or plainMax, see offAtMax) - or null
	bool        offAtMax;       // true when the TOP of the range means "off"

	double toPlain (double normalized) const;
	double toNormalized (double plain) const;
	double toInternal (double normalized) const;
	double plainToInternal (double plain) const;
	double defaultNormalized () const { return toNormalized (plainDefault); }
};

/** The table, indexed by id. */
extern const ParamDef kParams[kNumParams];

/** Look a definition up by id, range-checked. kBypass and kProgram have
    their own entries; anything else past the end gets an empty def, so a
    missed range check produces a visibly empty parameter rather than a
    plausible wrong one. */
const ParamDef& paramDef (ParamID id);

/** The text a host shows for a value: "300 Hz", "-24.0 dB", "Off",
    "24 dB/oct". The controller and the tests both call it, so what is on
    screen is exactly what the table says. */
void formatValue (const ParamDef& def, double normalized, char* out, std::size_t outSize);

/** Parse what a user typed back into a normalised value ("Off" too).
    False when it is not a number. */
bool parseValue (const ParamDef& def, const char* text, double& normalizedOut);

//------------------------------------------------------------------------
// Enumerations, by index (the plain value IS the index)
//------------------------------------------------------------------------
enum Slope { kSlope6, kSlope12, kSlope24, kSlope48, kNumSlopes };
enum Curve { kCurveSoft, kCurveTube, kCurveHard, kCurveFold, kCurveRectify, kNumCurves };
enum Mains { kMains50, kMains60 };
enum BeepWhen { kBeepAtEnd, kBeepStartAndEnd };
enum DropoutFill { kFillSilence, kFillNoise, kFillHold };
enum VocoderMode { kVocoderLpc, kVocoderRobot };

//------------------------------------------------------------------------
// The "off" ends. Kept here, beside the table, so the DSP's notion of
// neutral cannot drift from the defaults.
//------------------------------------------------------------------------
constexpr int kSpeakerModel = 0, kSpeakerIr = 1;
constexpr double kCutOffLow   = 20.0;      // a low cut at 20 Hz is off
constexpr double kCutOffHigh  = 20000.0;   // a high cut at 20 kHz is off
constexpr double kLevelOffDb  = -90.0;     // hiss, hum, whistle, crackle, beep, echo
constexpr double kCodecRateOff = 48000.0;
constexpr double kBitsOff     = 24.0;

//------------------------------------------------------------------------
} // namespace VocalProcessor
