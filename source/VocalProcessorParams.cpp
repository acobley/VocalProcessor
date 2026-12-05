//------------------------------------------------------------------------
// VocalProcessor - the parameter table
//
// Transcribed from the design's parameter table (ids 0-70) and extended
// by two (71-72), then by the feedback howl (73-74) and the speaker IR
// mode (75). Every default is the neutral value. Do not change a
// range or a default without asking what it does to saved projects: the
// host stores NORMALISED values, so a changed range moves every saved
// setting.
//------------------------------------------------------------------------

#include "VocalProcessorParams.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace VocalProcessor {

namespace {

const char* const kSlopeNames[]   = { "6 dB/oct", "12 dB/oct", "24 dB/oct", "48 dB/oct" };
const char* const kCurveNames[]   = { "Soft", "Tube", "Hard", "Fold", "Rectify" };
const char* const kMainsNames[]   = { "50 Hz", "60 Hz" };
const char* const kBeepNames[]    = { "End", "Start and end" };
const char* const kFillNames[]    = { "Silence", "Noise", "Hold" };
const char* const kModeNames[]    = { "LPC", "Robot" };
const char* const kOffOnNames[]   = { "Off", "On" };
const char* const kSpeakerTypeNames[] = { "Model", "IR" };

constexpr ParamType F = ParamType::Float;
constexpr ParamType E = ParamType::Enum;
constexpr ParamType I = ParamType::Int;
constexpr Taper     L = Taper::Linear;
constexpr Taper     G = Taper::Log;

} // namespace

//------------------------------------------------------------------------
// id                  title                 units    type taper  min       max       default   intMin  intMax  names        steps off    offAtMax
const ParamDef kParams[kNumParams] =
{
	{ kInputGain,       "Input Gain",         "dB",    F, L,   -24.0,     24.0,      0.0,    -24.0,   24.0,  nullptr,      0, nullptr, false },

	{ kLowCut,          "Low Cut",            "Hz",    F, G,    20.0,   2000.0,     20.0,     20.0, 2000.0,  nullptr,      0, "Off",   false },
	{ kLowCutSlope,     "Low Cut Slope",      "",      E, L,     0.0,      3.0,      1.0,      0.0,    3.0,  kSlopeNames,  3, nullptr, false },
	{ kHighCut,         "High Cut",           "Hz",    F, G,   500.0,  20000.0,  20000.0,    500.0, 20000.0, nullptr,      0, "Off",   true  },
	{ kHighCutSlope,    "High Cut Slope",     "",      E, L,     0.0,      3.0,      1.0,      0.0,    3.0,  kSlopeNames,  3, nullptr, false },
	{ kCornerResonance, "Corner Resonance",   "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kHonkFreq,        "Honk Frequency",     "Hz",    F, G,   150.0,   6000.0,   1000.0,    150.0, 6000.0,  nullptr,      0, nullptr, false },
	{ kHonkGain,        "Honk Gain",          "dB",    F, L,   -12.0,     18.0,      0.0,    -12.0,   18.0,  nullptr,      0, nullptr, false },
	{ kHonkQ,           "Honk Q",             "",      F, G,     0.3,      8.0,      1.0,      0.3,    8.0,  nullptr,      0, nullptr, false },

	{ kThreshold,       "Threshold",          "dB",    F, L,   -60.0,      0.0,      0.0,    -60.0,    0.0,  nullptr,      0, nullptr, false },
	{ kRatio,           "Ratio",              ":1",    F, G,     1.0,     20.0,      1.0,      1.0,   20.0,  nullptr,      0, nullptr, false },
	{ kAttack,          "Attack",             "ms",    F, G,     0.1,    100.0,      5.0,      0.1,  100.0,  nullptr,      0, nullptr, false },
	{ kRelease,         "Release",            "ms",    F, G,    10.0,   1000.0,    150.0,     10.0, 1000.0,  nullptr,      0, nullptr, false },

	{ kDrive,           "Drive",              "dB",    F, L,     0.0,     48.0,      0.0,      0.0,   48.0,  nullptr,      0, nullptr, false },
	{ kCurve,           "Curve",              "",      E, L,     0.0,      4.0,      0.0,      0.0,    4.0,  kCurveNames,  4, nullptr, false },
	{ kBias,            "Bias",               "%",     F, L,  -100.0,    100.0,      0.0,     -1.0,    1.0,  nullptr,      0, nullptr, false },

	{ kCarrierFreq,     "Carrier",            "Hz",    F, G,     0.1,   4000.0,     30.0,      0.1, 4000.0,  nullptr,      0, nullptr, false },
	{ kModDepth,        "Mod Depth",          "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kAmRing,          "AM - Ring",          "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kCarrierShape,    "Carrier Shape",      "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kFreqShift,       "Freq Shift",         "Hz",    F, L,  -500.0,    500.0,      0.0,   -500.0,  500.0,  nullptr,      0, nullptr, false },

	{ kCodecRate,       "Codec Rate",         "Hz",    F, G,  1000.0,  48000.0,  48000.0,   1000.0, 48000.0, nullptr,      0, "Off",   true  },
	{ kAntiAlias,       "Anti-alias",         "%",     F, L,     0.0,    100.0,    100.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kBits,            "Bits",               "bits",  I, L,     2.0,     24.0,     24.0,      2.0,   24.0,  nullptr,     22, "Off",   true  },
	{ kCompanding,      "Companding",         "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },

	{ kFadeDepth,       "Fade Depth",         "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kFadeRate,        "Fade Rate",          "Hz",    F, G,     0.02,     2.0,      0.1,      0.02,   2.0,  nullptr,      0, nullptr, false },
	{ kDropouts,        "Dropouts",           "/s",    F, L,     0.0,      5.0,      0.0,      0.0,    5.0,  nullptr,      0, nullptr, false },
	{ kDropoutLength,   "Dropout Length",     "ms",    F, G,     5.0,    300.0,     50.0,      5.0,  300.0,  nullptr,      0, nullptr, false },
	{ kWobbleDepth,     "Wobble Depth",       "%",     F, L,     0.0,      2.0,      0.0,      0.0,    0.02, nullptr,      0, nullptr, false },
	{ kWobbleRate,      "Wobble Rate",        "Hz",    F, G,     0.1,     12.0,      1.0,      0.1,   12.0,  nullptr,      0, nullptr, false },

	{ kHissLevel,       "Hiss Level",         "dB",    F, L,   -90.0,    -12.0,    -90.0,    -90.0,  -12.0,  nullptr,      0, "Off",   false },
	{ kHissColour,      "Hiss Colour",        "",      F, L,  -100.0,    100.0,      0.0,     -1.0,    1.0,  nullptr,      0, nullptr, false },
	{ kHumLevel,        "Hum Level",          "dB",    F, L,   -90.0,    -12.0,    -90.0,    -90.0,  -12.0,  nullptr,      0, "Off",   false },
	{ kHumMains,        "Hum Mains",          "",      E, L,     0.0,      1.0,      0.0,      0.0,    1.0,  kMainsNames,  1, nullptr, false },
	{ kHumBuzz,         "Hum Buzz",           "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kCrackleDensity,  "Crackle Density",    "/s",    F, L,     0.0,     50.0,      0.0,      0.0,   50.0,  nullptr,      0, "Off",   false },
	{ kCrackleLevel,    "Crackle Level",      "dB",    F, L,   -90.0,    -12.0,    -40.0,    -90.0,  -12.0,  nullptr,      0, "Off",   false },
	{ kWhistleLevel,    "Whistle Level",      "dB",    F, L,   -90.0,    -12.0,    -90.0,    -90.0,  -12.0,  nullptr,      0, "Off",   false },
	{ kWhistleFreq,     "Whistle Frequency",  "Hz",    F, G,   100.0,  16000.0,   1000.0,    100.0, 16000.0, nullptr,      0, nullptr, false },
	{ kWhistleDrift,    "Whistle Drift",      "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kNoiseFollow,     "Noise Follow",       "%",     F, L,  -100.0,    100.0,      0.0,     -1.0,    1.0,  nullptr,      0, nullptr, false },
	{ kSquelchTail,     "Squelch Tail",       "ms",    F, L,     0.0,    600.0,      0.0,      0.0,  600.0,  nullptr,      0, "Off",   false },
	{ kTailLevel,       "Tail Level",         "dB",    F, L,   -60.0,      0.0,    -12.0,    -60.0,    0.0,  nullptr,      0, nullptr, false },
	{ kBeepLevel,       "Beep Level",         "dB",    F, L,   -90.0,      0.0,    -90.0,    -90.0,    0.0,  nullptr,      0, "Off",   false },
	{ kBeepPitch,       "Beep Pitch",         "Hz",    F, G,   300.0,   3000.0,   1400.0,    300.0, 3000.0,  nullptr,      0, nullptr, false },
	{ kBeepWhen,        "Beep When",          "",      E, L,     0.0,      1.0,      0.0,      0.0,    1.0,  kBeepNames,   1, nullptr, false },

	{ kSpeakerAmount,   "Speaker Amount",     "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kSpeakerSize,     "Speaker Size",       "cm",    F, G,     2.0,     40.0,     10.0,      2.0,   40.0,  nullptr,      0, nullptr, false },
	{ kSpeakerBox,      "Box",                "%",     F, L,     0.0,    100.0,     50.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kHornLength,      "Horn Length",        "cm",    F, L,     0.0,    100.0,      0.0,      0.0,  100.0,  nullptr,      0, "Off",   false },
	{ kHornFeedback,    "Horn Feedback",      "%",     F, L,     0.0,     95.0,      0.0,      0.0,    0.95, nullptr,      0, nullptr, false },
	{ kRattle,          "Rattle",             "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },

	{ kPostLowCut,      "Post Low Cut",       "Hz",    F, G,    20.0,   2000.0,     20.0,     20.0, 2000.0,  nullptr,      0, "Off",   false },
	{ kPostHighCut,     "Post High Cut",      "Hz",    F, G,   500.0,  20000.0,  20000.0,    500.0, 20000.0, nullptr,      0, "Off",   true  },

	{ kEchoTime,        "Echo Time",          "ms",    F, G,    10.0,    800.0,    200.0,     10.0,  800.0,  nullptr,      0, nullptr, false },
	{ kEchoFeedback,    "Echo Feedback",      "%",     F, L,     0.0,     90.0,      0.0,      0.0,    0.9,  nullptr,      0, nullptr, false },
	{ kEchoLevel,       "Echo Level",         "dB",    F, L,   -90.0,      0.0,    -90.0,    -90.0,    0.0,  nullptr,      0, "Off",   false },
	{ kRoom,            "Room",               "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },

	{ kWidth,           "Width",              "%",     F, L,     0.0,    100.0,    100.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kMix,             "Mix",                "%",     F, L,     0.0,    100.0,    100.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kOutputTrim,      "Output Trim",        "dB",    F, L,   -24.0,     24.0,      0.0,    -24.0,   24.0,  nullptr,      0, nullptr, false },

	{ kDriveSag,        "Drive Sag",          "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kDriveTilt,       "Drive Tilt",         "",      F, L,  -100.0,    100.0,      0.0,     -1.0,    1.0,  nullptr,      0, nullptr, false },
	{ kFadeSelectivity, "Fade Selectivity",   "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kDropoutFill,     "Dropout Fill",       "",      E, L,     0.0,      2.0,      0.0,      0.0,    2.0,  kFillNames,   2, nullptr, false },
	{ kWhistleKeying,   "Whistle Keying",     "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kSpeakerModes,    "Speaker Modes",      "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kVocoderAmount,   "Vocoder Amount",     "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, nullptr, false },
	{ kVocoderFrame,    "Vocoder Frame",      "ms",    F, L,    10.0,     40.0,     20.0,     10.0,   40.0,  nullptr,      0, nullptr, false },
	{ kVocoderOrder,    "Vocoder Order",      "",      I, L,     4.0,     20.0,     10.0,      4.0,   20.0,  nullptr,     16, nullptr, false },

	{ kVocoderMode,     "Vocoder Mode",       "",      E, L,     0.0,      1.0,      0.0,      0.0,    1.0,  kModeNames,   1, nullptr, false },
	{ kRobotPitch,      "Robot Pitch",        "Hz",    F, G,    40.0,    400.0,    100.0,     40.0,  400.0,  nullptr,      0, nullptr, false },

	{ kHowl,            "Howl",               "%",     F, L,     0.0,    100.0,      0.0,      0.0,    1.0,  nullptr,      0, "Off",   false },
	{ kHowlPitch,       "Howl Pitch",         "Hz",    F, G,   500.0,   4000.0,   1500.0,    500.0, 4000.0,  nullptr,      0, nullptr, false },

	{ kSpeakerType,     "Speaker Type",       "",      E, L,     0.0,      1.0,      0.0,      0.0,    1.0,  kSpeakerTypeNames, 1, nullptr, false },
};

namespace {

const ParamDef kBypassDef =
	{ kBypass,           "Bypass",            "",      ParamType::Bool, L, 0.0, 1.0, 0.0, 0.0, 1.0, kOffOnNames, 1, nullptr, false };

// The program selector's range is filled in by the controller from the
// preset count; this entry only exists so that paramDef(kProgram) is not
// the empty one.
const ParamDef kProgramDef =
	{ kProgram,          "Preset",            "",      ParamType::Enum, L, 0.0, 1.0, 0.0, 0.0, 1.0, nullptr,     0, nullptr, false };

const ParamDef kInvalidDef =
	{ 0,                 "",                  "",      ParamType::Float, L, 0.0, 0.0, 0.0, 0.0, 0.0, nullptr,    0, nullptr, false };

double clamp01 (double v)
{
	if (! (v >= 0.0))   // also catches NaN
		return 0.0;
	if (v > 1.0)
		return 1.0;
	return v;
}

} // namespace

//------------------------------------------------------------------------
const ParamDef& paramDef (ParamID id)
{
	if (id < kNumParams)
		return kParams[id];
	if (id == kBypass)
		return kBypassDef;
	if (id == kProgram)
		return kProgramDef;
	return kInvalidDef;
}

//------------------------------------------------------------------------
double ParamDef::toPlain (double normalized) const
{
	const double n = clamp01 (normalized);
	double v;
	if (taper == Taper::Log && plainMin > 0.0)
		v = plainMin * std::pow (plainMax / plainMin, n);
	else
		v = plainMin + n * (plainMax - plainMin);

	// Stepped parameters land exactly on their steps, so that "24 bits"
	// really is 24.0 and the DSP's off test is an equality.
	if (stepCount > 0 && plainMax > plainMin)
	{
		const double step = (plainMax - plainMin) / stepCount;
		v = plainMin + std::floor ((v - plainMin) / step + 0.5) * step;
	}

	// The ends are exact as well: pow() of 1.0 need not give back max.
	if (n <= 0.0)
		v = plainMin;
	else if (n >= 1.0)
		v = plainMax;
	return v;
}

//------------------------------------------------------------------------
double ParamDef::toNormalized (double plain) const
{
	if (plainMax == plainMin)
		return 0.0;
	if (plain <= plainMin)
		return 0.0;
	if (plain >= plainMax)
		return 1.0;
	if (taper == Taper::Log && plainMin > 0.0)
		return std::log (plain / plainMin) / std::log (plainMax / plainMin);
	return (plain - plainMin) / (plainMax - plainMin);
}

//------------------------------------------------------------------------
double ParamDef::plainToInternal (double plain) const
{
	if (plainMax == plainMin)
		return internalMin;
	// Exact at the ends, which is what the DSP's neutral tests compare.
	if (plain <= plainMin)
		return internalMin;
	if (plain >= plainMax)
		return internalMax;
	if (internalMin == plainMin && internalMax == plainMax)
		return plain;
	return internalMin + (plain - plainMin) / (plainMax - plainMin) * (internalMax - internalMin);
}

double ParamDef::toInternal (double normalized) const
{
	return plainToInternal (toPlain (normalized));
}

//------------------------------------------------------------------------
void formatValue (const ParamDef& def, double normalized, char* out, std::size_t outSize)
{
	if (out == nullptr || outSize == 0)
		return;
	out[0] = '\0';

	double plain = def.toPlain (normalized);

	if ((def.type == ParamType::Enum || def.type == ParamType::Bool) && def.names != nullptr)
	{
		const int index = static_cast<int> (plain - def.plainMin + 0.5);
		const int count = def.stepCount + 1;
		std::snprintf (out, outSize, "%s", def.names[index < 0 ? 0 : (index >= count ? count - 1 : index)]);
		return;
	}

	if (def.offText != nullptr)
	{
		const bool atOff = def.offAtMax ? (plain >= def.plainMax) : (plain <= def.plainMin);
		if (atOff)
		{
			std::snprintf (out, outSize, "%s", def.offText);
			return;
		}
	}

	// Enough digits to see a change, no more - and a plain "0" for zero,
	// so the panel does not fill with "0.000 %".
	const double a = std::fabs (plain);
	const bool percent = std::strcmp (def.units, "%") == 0;
	const bool db = std::strcmp (def.units, "dB") == 0;
	int decimals;
	if (def.type == ParamType::Int || a < 1e-9)
		decimals = 0;
	else if (db)
		decimals = 1;
	else if (percent)
		decimals = (a >= 10.0) ? 0 : 1;
	else if (a >= 100.0)
		decimals = 0;
	else if (a >= 10.0)
		decimals = 1;
	else if (a >= 1.0)
		decimals = 2;
	else
		decimals = 3;
	if (a < 1e-9)
		plain = 0.0;   // never "-0"

	std::snprintf (out, outSize, "%.*f", decimals, plain);
}

//------------------------------------------------------------------------
bool parseValue (const ParamDef& def, const char* text, double& normalizedOut)
{
	if (text == nullptr)
		return false;

	while (*text == ' ')
		++text;

	if (def.names != nullptr)
	{
		for (int i = 0; i <= def.stepCount; ++i)
		{
			if (std::strcmp (text, def.names[i]) == 0)
			{
				normalizedOut = def.toNormalized (def.plainMin + i);
				return true;
			}
		}
	}

	if (def.offText != nullptr && std::strcmp (text, def.offText) == 0)
	{
		normalizedOut = def.offAtMax ? 1.0 : 0.0;
		return true;
	}

	char* end = nullptr;
	const double v = std::strtod (text, &end);
	if (end == text || ! std::isfinite (v))
		return false;

	// "4.5k" for 4500 Hz.
	double plain = v;
	if (end != nullptr && (*end == 'k' || *end == 'K'))
		plain *= 1000.0;

	normalizedOut = def.toNormalized (plain);
	return true;
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
