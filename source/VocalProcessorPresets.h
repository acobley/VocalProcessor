//------------------------------------------------------------------------
// VocalProcessor - factory presets
//
// Each effect is a stored setting of the one chain: the values the design
// cards list, plus the additions its emulation check called for (drive
// sag, fade selectivity, speaker modes, dropout fill, whistle keying, the
// vocoder). Anything a preset does not name stays at its neutral default,
// so a preset is the whole sound - nothing leaks in from the last one.
//
// They reach the host as a VST3 program list behind the kProgram
// parameter, which Steinberg's AU wrapper turns into AU factory presets,
// so they appear in the host's own preset menu either way.
//
// The processor and the controller both apply them from this one table,
// so the sound and the knobs cannot disagree. No SDK header.
//------------------------------------------------------------------------

#pragma once

#include "VocalProcessorParams.h"

namespace VocalProcessor {

struct PresetValue
{
	ParamID id;
	double  plain;   // in the units the user sees: Hz, dB, %, an enum index
};

int factoryPresetCount ();
const char* factoryPresetName (int index);

/** Every parameter's normalised value for preset `index` (defaults for
    anything it does not name). False for an index out of range. */
bool factoryPresetValues (int index, double normalizedOut[kNumParams]);

/** The preset's own list, for the tests. */
const PresetValue* factoryPresetList (int index, int& countOut);

/** The program parameter's normalised value -> preset index, accepting
    BOTH conventions: the VST3 one, i / (count - 1), and the one
    Steinberg's AU wrapper sends from NewFactoryPresetSet, i / count.
    Decoding with round (v * (count - 1)) - the obvious choice - picks the
    preset BELOW the one asked for near the top of an AU host's menu. */
int presetIndexFromNormalized (double normalized);
double presetNormalizedFromIndex (int index);

} // namespace VocalProcessor
