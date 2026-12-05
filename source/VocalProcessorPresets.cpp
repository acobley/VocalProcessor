//------------------------------------------------------------------------
// VocalProcessor - factory presets
//
// Values are PLAIN (what the panel shows). Output Trim on each is the
// level match measured by tests/DspTests.cpp against a -12 dBFS synthetic
// voice; re-run it and update the trims if a block's gain changes.
//------------------------------------------------------------------------

#include "VocalProcessorPresets.h"

#include <cmath>

namespace VocalProcessor {

namespace {

struct Preset
{
	const char* name;
	const PresetValue* values;
	int count;
};

#define VP_PRESET(name, list) { name, list, static_cast<int> (sizeof (list) / sizeof (list[0])) }

// Slopes and curves by index, for legibility.
constexpr double S12 = kSlope12, S24 = kSlope24, S48 = kSlope48;
constexpr double SOFT = kCurveSoft, TUBE = kCurveTube, HARD = kCurveHard;

//------------------------------------------------------------------------
const PresetValue kClean[] = {
	{ kOutputTrim, 0.0 },
};

// Analogue landline into a digital exchange.
const PresetValue kTelephone[] = {
	{ kLowCut, 300 }, { kLowCutSlope, S24 }, { kHighCut, 3400 }, { kHighCutSlope, S24 },
	{ kHonkFreq, 1800 }, { kHonkGain, 4 }, { kHonkQ, 1.2 },
	{ kThreshold, -24 }, { kRatio, 3 }, { kAttack, 5 }, { kRelease, 120 },
	{ kCurve, SOFT }, { kDrive, 9 }, { kBias, 10 }, { kDriveSag, 25 },
	{ kCodecRate, 8000 }, { kAntiAlias, 100 }, { kBits, 12 }, { kCompanding, 60 },
	{ kHissLevel, -54 }, { kHumLevel, -60 }, { kHumMains, kMains50 }, { kHumBuzz, 20 },
	{ kCrackleDensity, 2 }, { kCrackleLevel, -48 },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 4 }, { kSpeakerBox, 50 },
	{ kPostLowCut, 350 }, { kPostHighCut, 3200 },
	{ kWidth, 0 }, { kOutputTrim, -7.5 },
};

// Low-bitrate cellular call on a weak signal: no hiss, the damage is
// digital. Part vocoder and frame-repeat dropouts, per the emulation check.
const PresetValue kMobile[] = {
	{ kLowCut, 200 }, { kLowCutSlope, S24 }, { kHighCut, 3400 }, { kHighCutSlope, S48 },
	{ kThreshold, -30 }, { kRatio, 6 }, { kAttack, 1 }, { kRelease, 60 },
	{ kVocoderAmount, 35 }, { kVocoderFrame, 20 }, { kVocoderOrder, 10 }, { kVocoderMode, kVocoderLpc },
	{ kCodecRate, 8000 }, { kAntiAlias, 100 }, { kBits, 6 }, { kCompanding, 100 },
	{ kDropouts, 0.3 }, { kDropoutLength, 60 }, { kDropoutFill, kFillHold },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 3 }, { kSpeakerBox, 30 },
	{ kWidth, 0 }, { kOutputTrim, -5.5 },
};

// Hand-held megaphone in the street.
const PresetValue kLoudHailer[] = {
	{ kLowCut, 500 }, { kLowCutSlope, S24 }, { kHighCut, 4500 }, { kHighCutSlope, S24 },
	{ kCornerResonance, 40 }, { kHonkFreq, 1200 }, { kHonkGain, 9 }, { kHonkQ, 2 },
	{ kThreshold, -18 }, { kRatio, 4 }, { kAttack, 3 }, { kRelease, 100 },
	{ kCurve, HARD }, { kDrive, 24 }, { kBias, 20 }, { kDriveSag, 40 },
	{ kHissLevel, -60 },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 25 }, { kSpeakerBox, 70 },
	{ kHornLength, 45 }, { kHornFeedback, 55 }, { kRattle, 40 }, { kSpeakerModes, 60 },
	{ kPostLowCut, 600 }, { kPostHighCut, 5000 },
	{ kEchoTime, 180 }, { kEchoFeedback, 25 }, { kEchoLevel, -14 }, { kRoom, 30 },
	{ kWidth, 0 }, { kOutputTrim, -1.0 },
};

// Medium-wave broadcast on a transistor set.
const PresetValue kAmRadio[] = {
	{ kLowCut, 120 }, { kLowCutSlope, S12 }, { kHighCut, 4500 }, { kHighCutSlope, S24 },
	{ kThreshold, -30 }, { kRatio, 8 }, { kAttack, 2 }, { kRelease, 400 },
	{ kCurve, TUBE }, { kDrive, 6 },
	{ kFadeDepth, 30 }, { kFadeRate, 0.15 }, { kFadeSelectivity, 50 },
	{ kHissLevel, -40 }, { kHissColour, -30 },
	{ kCrackleDensity, 6 }, { kCrackleLevel, -36 },
	{ kWhistleLevel, -42 }, { kWhistleFreq, 1200 }, { kWhistleDrift, 40 },
	{ kNoiseFollow, -30 },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 8 }, { kSpeakerBox, 50 },
	{ kPostHighCut, 4000 },
	{ kWidth, 0 }, { kOutputTrim, -6.0 },
};

// HF single sideband, slightly off tune.
const PresetValue kHamRadio[] = {
	{ kLowCut, 300 }, { kLowCutSlope, S48 }, { kHighCut, 2700 }, { kHighCutSlope, S48 },
	{ kThreshold, -28 }, { kRatio, 10 }, { kAttack, 1 }, { kRelease, 80 },
	{ kCurve, HARD }, { kDrive, 12 },
	{ kFreqShift, 60 },
	{ kFadeDepth, 60 }, { kFadeRate, 0.08 }, { kFadeSelectivity, 70 },
	{ kHissLevel, -34 }, { kHissColour, 20 },
	{ kCrackleDensity, 10 }, { kCrackleLevel, -30 },
	{ kWhistleLevel, -40 }, { kWhistleFreq, 800 }, { kWhistleDrift, 60 }, { kWhistleKeying, 70 },
	{ kNoiseFollow, -50 },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 10 }, { kSpeakerBox, 40 },
	{ kPostLowCut, 300 }, { kPostHighCut, 2800 },
	{ kWidth, 0 }, { kOutputTrim, 0.0 },
};

// Analogue FM two-way handset.
const PresetValue kPoliceFm[] = {
	{ kLowCut, 300 }, { kLowCutSlope, S24 }, { kHighCut, 3000 }, { kHighCutSlope, S24 },
	{ kHonkFreq, 2000 }, { kHonkGain, 3 },
	{ kThreshold, -20 }, { kRatio, 6 }, { kAttack, 2 }, { kRelease, 90 },
	{ kCurve, HARD }, { kDrive, 18 }, { kBias, 15 },
	{ kDropouts, 0.1 }, { kDropoutLength, 40 }, { kDropoutFill, kFillNoise },
	{ kHissLevel, -42 }, { kHissColour, 30 }, { kNoiseFollow, 60 },
	{ kSquelchTail, 180 }, { kTailLevel, -12 },
	{ kBeepLevel, -18 }, { kBeepPitch, 1400 }, { kBeepWhen, kBeepAtEnd },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 5 }, { kSpeakerBox, 40 }, { kRattle, 20 },
	{ kPostHighCut, 3200 },
	{ kWidth, 0 }, { kOutputTrim, -6.0 },
};

// Modern digital trunked radio: the speech model is the sound.
const PresetValue kPoliceDigital[] = {
	{ kLowCut, 300 }, { kLowCutSlope, S24 }, { kHighCut, 3400 }, { kHighCutSlope, S48 },
	{ kThreshold, -24 }, { kRatio, 6 }, { kAttack, 2 }, { kRelease, 80 },
	{ kVocoderAmount, 100 }, { kVocoderFrame, 20 }, { kVocoderOrder, 10 }, { kVocoderMode, kVocoderLpc },
	{ kCodecRate, 8000 }, { kAntiAlias, 100 },
	{ kDropouts, 0.2 }, { kDropoutLength, 40 }, { kDropoutFill, kFillHold },
	{ kBeepLevel, -24 }, { kBeepPitch, 1000 }, { kBeepWhen, kBeepAtEnd },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 5 }, { kSpeakerBox, 40 },
	{ kPostLowCut, 300 }, { kPostHighCut, 3300 },
	{ kWidth, 0 }, { kOutputTrim, -7.5 },
};

// 1960s to 70s CRT set in a living room.
const PresetValue kOldTv[] = {
	{ kLowCut, 150 }, { kLowCutSlope, S12 }, { kHighCut, 6000 }, { kHighCutSlope, S12 },
	{ kHonkFreq, 900 }, { kHonkGain, 5 }, { kHonkQ, 1.5 },
	{ kThreshold, -18 }, { kRatio, 2 }, { kAttack, 10 }, { kRelease, 200 },
	{ kCurve, TUBE }, { kDrive, 6 }, { kBias, 20 },
	{ kWhistleLevel, -48 }, { kWhistleFreq, 15625 }, { kWhistleDrift, 0 },
	{ kHumLevel, -48 }, { kHumMains, kMains50 }, { kHumBuzz, 60 }, { kHissLevel, -52 },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 12 }, { kSpeakerBox, 60 }, { kRattle, 15 }, { kSpeakerModes, 50 },
	{ kPostHighCut, 16000 },
	{ kRoom, 15 },
	{ kWidth, 0 }, { kOutputTrim, -4.5 },
};

// 1930s to 40s valve wireless in a wooden cabinet.
const PresetValue kOldRadio[] = {
	{ kLowCut, 90 }, { kLowCutSlope, S12 }, { kHighCut, 5000 }, { kHighCutSlope, S12 },
	{ kHonkFreq, 700 }, { kHonkGain, 4 }, { kHonkQ, 1 },
	{ kCurve, TUBE }, { kDrive, 10 }, { kBias, 30 }, { kDriveSag, 50 }, { kDriveTilt, -40 },
	{ kFadeDepth, 20 }, { kFadeRate, 0.1 },
	{ kHumLevel, -42 }, { kHumMains, kMains50 }, { kHumBuzz, 30 },
	{ kHissLevel, -46 }, { kHissColour, -40 },
	{ kCrackleDensity, 4 }, { kCrackleLevel, -40 },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 20 }, { kSpeakerBox, 70 },
	{ kPostLowCut, 100 }, { kPostHighCut, 4500 },
	{ kRoom, 10 },
	{ kWidth, 0 }, { kOutputTrim, 0.0 },
};

// Space-to-ground voice loop, Quindar tones at each end.
const PresetValue kMissionControl[] = {
	{ kLowCut, 300 }, { kLowCutSlope, S24 }, { kHighCut, 3000 }, { kHighCutSlope, S24 },
	{ kThreshold, -30 }, { kRatio, 10 }, { kAttack, 1 }, { kRelease, 100 },
	{ kCurve, HARD }, { kDrive, 14 },
	{ kHissLevel, -38 }, { kHissColour, 40 }, { kNoiseFollow, 80 },
	{ kBeepLevel, -16 }, { kBeepPitch, 2525 }, { kBeepWhen, kBeepStartAndEnd },
	{ kSpeakerAmount, 80 }, { kSpeakerSize, 6 },
	{ kWidth, 0 }, { kOutputTrim, -11.0 },
};

// Acoustic horn player, worn shellac.
const PresetValue kGramophone[] = {
	{ kLowCut, 200 }, { kLowCutSlope, S12 }, { kHighCut, 5000 }, { kHighCutSlope, S24 },
	{ kHonkFreq, 1500 }, { kHonkGain, 6 }, { kHonkQ, 1 },
	{ kCurve, SOFT }, { kDrive, 4 },
	{ kWobbleDepth, 0.4 }, { kWobbleRate, 1.3 },
	{ kCrackleDensity, 25 }, { kCrackleLevel, -30 },
	{ kHissLevel, -36 }, { kHissColour, -50 },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 30 }, { kHornLength, 60 }, { kHornFeedback, 40 },
	{ kPostHighCut, 4500 },
	{ kWidth, 0 }, { kOutputTrim, 0.0 },
};

// Classic sci-fi machine voice.
const PresetValue kRingRobot[] = {
	{ kLowCut, 120 }, { kHighCut, 12000 },
	{ kCurve, SOFT }, { kDrive, 6 },
	{ kCarrierFreq, 30 }, { kModDepth, 100 }, { kAmRing, 100 }, { kCarrierShape, 0 },
	{ kCodecRate, 16000 }, { kAntiAlias, 50 }, { kBits, 8 },
	{ kSpeakerAmount, 60 }, { kSpeakerSize, 10 }, { kHornLength, 8 }, { kHornFeedback, 70 },
	{ kEchoTime, 40 }, { kEchoFeedback, 30 }, { kEchoLevel, -12 },
	{ kOutputTrim, 4.5 },
};

// Weathered outdoor speaker post.
const PresetValue kDriveThru[] = {
	{ kLowCut, 400 }, { kLowCutSlope, S24 }, { kHighCut, 3500 }, { kHighCutSlope, S24 },
	{ kThreshold, -22 }, { kRatio, 5 }, { kAttack, 3 }, { kRelease, 100 },
	{ kCurve, HARD }, { kDrive, 20 }, { kBias, 25 },
	{ kCodecRate, 11025 }, { kBits, 8 },
	{ kDropouts, 0.2 }, { kDropoutLength, 30 },
	{ kHumLevel, -40 }, { kHumMains, kMains60 }, { kHumBuzz, 80 }, { kHissLevel, -44 },
	{ kSpeakerAmount, 100 }, { kSpeakerSize, 6 }, { kRattle, 50 },
	{ kWidth, 0 }, { kOutputTrim, -6.0 },
};

// SpyBand's filter bank as a channel vocoder on a fixed buzz.
const PresetValue kBankRobot[] = {
	{ kLowCut, 80 },
	{ kVocoderAmount, 100 }, { kVocoderMode, kVocoderRobot }, { kVocoderOrder, 16 },
	{ kVocoderFrame, 20 }, { kRobotPitch, 90 },
	{ kCurve, SOFT }, { kDrive, 3 },
	{ kEchoTime, 60 }, { kEchoFeedback, 20 }, { kEchoLevel, -16 },
	{ kOutputTrim, 2.0 },
};

// A studio desk with tea in it. The low end has shorted out (a steep cut
// at 250 Hz), the wet op-amps clip lopsided, a corroded contact crackles
// in time with the signal (Noise Follow) and drops out for a moment now
// and then, and the earth is lifting, so it hums. The top end still works.
const PresetValue kBrokenDesk[] = {
	{ kLowCut, 250 }, { kLowCutSlope, S24 }, { kCornerResonance, 30 },
	{ kHonkFreq, 2500 }, { kHonkGain, 3 }, { kHonkQ, 1.0 },
	{ kCurve, HARD }, { kDrive, 10 }, { kBias, 35 }, { kDriveSag, 30 },
	{ kDropouts, 0.6 }, { kDropoutLength, 15 }, { kDropoutFill, kFillSilence },
	{ kCrackleDensity, 14 }, { kCrackleLevel, -30 }, { kNoiseFollow, 80 },
	{ kHumLevel, -58 }, { kHumMains, kMains50 }, { kHumBuzz, 40 }, { kHissLevel, -64 },
	{ kOutputTrim, -1.7 },
};

const Preset kPresets[] = {
	VP_PRESET ("Clean", kClean),
	VP_PRESET ("Telephone Line", kTelephone),
	VP_PRESET ("Mobile Phone", kMobile),
	VP_PRESET ("Loud Hailer", kLoudHailer),
	VP_PRESET ("AM Radio", kAmRadio),
	VP_PRESET ("Ham Radio", kHamRadio),
	VP_PRESET ("Police Radio (FM)", kPoliceFm),
	VP_PRESET ("Police Radio (Digital)", kPoliceDigital),
	VP_PRESET ("Old TV", kOldTv),
	VP_PRESET ("Old Radio", kOldRadio),
	VP_PRESET ("Mission Control", kMissionControl),
	VP_PRESET ("Gramophone 78", kGramophone),
	VP_PRESET ("Ring-Mod Robot", kRingRobot),
	VP_PRESET ("Drive-Thru Intercom", kDriveThru),
	VP_PRESET ("Channel Vocoder Robot", kBankRobot),
	VP_PRESET ("Broken Mixing Desk", kBrokenDesk),
};

constexpr int kPresetCount = static_cast<int> (sizeof (kPresets) / sizeof (kPresets[0]));

} // namespace

//------------------------------------------------------------------------
int factoryPresetCount () { return kPresetCount; }

const char* factoryPresetName (int index)
{
	return (index >= 0 && index < kPresetCount) ? kPresets[index].name : "";
}

const PresetValue* factoryPresetList (int index, int& countOut)
{
	if (index < 0 || index >= kPresetCount)
	{
		countOut = 0;
		return nullptr;
	}
	countOut = kPresets[index].count;
	return kPresets[index].values;
}

bool factoryPresetValues (int index, double normalizedOut[kNumParams])
{
	if (index < 0 || index >= kPresetCount)
		return false;
	for (ParamID id = 0; id < kNumParams; ++id)
		normalizedOut[id] = kParams[id].defaultNormalized ();
	const Preset& p = kPresets[index];
	for (int i = 0; i < p.count; ++i)
		if (p.values[i].id < kNumParams)
			normalizedOut[p.values[i].id] = kParams[p.values[i].id].toNormalized (p.values[i].plain);
	return true;
}

//------------------------------------------------------------------------
int presetIndexFromNormalized (double v)
{
	if (! (v > 0.0))
		return 0;
	const int i = static_cast<int> (std::floor (v * kPresetCount + 1e-4));
	return (i >= kPresetCount) ? kPresetCount - 1 : i;
}

double presetNormalizedFromIndex (int index)
{
	if (kPresetCount <= 1 || index <= 0)
		return 0.0;
	if (index >= kPresetCount - 1)
		return 1.0;
	return static_cast<double> (index) / (kPresetCount - 1);
}

} // namespace VocalProcessor
