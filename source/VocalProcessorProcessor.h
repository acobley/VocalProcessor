//------------------------------------------------------------------------
// VocalProcessor - audio processor
//
// Host plumbing only. The chain is in VocalProcessorDsp.h and knows
// nothing about VST3.
//------------------------------------------------------------------------

#pragma once

#include "VocalProcessorDsp.h"
#include "VocalProcessorParams.h"

#include "public.sdk/source/vst/vstaudioeffect.h"

#include <vector>

namespace VocalProcessor {

//------------------------------------------------------------------------
class Processor : public Steinberg::Vst::AudioEffect
{
public:
	Processor ();
	~Processor () SMTG_OVERRIDE = default;

	static Steinberg::FUnknown* createInstance (void*)
	{
		return (Steinberg::Vst::IAudioProcessor*)new Processor;
	}

	Steinberg::tresult PLUGIN_API initialize (Steinberg::FUnknown* context) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setActive (Steinberg::TBool state) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setupProcessing (Steinberg::Vst::ProcessSetup& setup) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API canProcessSampleSize (Steinberg::int32 symbolicSampleSize) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setBusArrangements (Steinberg::Vst::SpeakerArrangement* inputs,
	                                                  Steinberg::int32 numIns,
	                                                  Steinberg::Vst::SpeakerArrangement* outputs,
	                                                  Steinberg::int32 numOuts) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API process (Steinberg::Vst::ProcessData& data) SMTG_OVERRIDE;

	Steinberg::tresult PLUGIN_API setState (Steinberg::IBStream* state) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API getState (Steinberg::IBStream* state) SMTG_OVERRIDE;

	Steinberg::uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE;

private:
	void applyParameterChanges (Steinberg::Vst::IParameterChanges* changes);
	void applyPreset (int index);
	void pushAllToDsp ();

	Dsp mDsp;
	double mParams[kNumParams];   // normalised, what the host sees
	bool mBypass = false;
	int mProgram = 0;
	double mSampleRate = 44100.0;

	// 64-bit hosts go through these; the line itself is 32-bit float in
	// and out (double inside). Sized in setupProcessing.
	std::vector<float> mScratchIn[2];
	std::vector<float> mScratchOut[2];
};

//------------------------------------------------------------------------
} // namespace VocalProcessor
