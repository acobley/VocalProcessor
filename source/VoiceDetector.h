//------------------------------------------------------------------------
// VocalProcessor - the two detectors that watch the DRY input
//
// TalkDetector answers "is someone talking?" It drives everything in the
// noise layer that reacts to the talker: noise follow, the squelch tail
// and the roger / Quindar beep. A gate with hysteresis and a hang time,
// so the end of a word is not the end of a transmission.
//
// VoicedDetector answers "is this sound voiced or unvoiced?" It is
// SpyBand's (Vocoder::voicedDetection, from CSpyBand), carried across with
// its 600 Hz / 5800 Hz filters, its envelope followers and the debounce
// SpyBand added (DEVIATION 7). The vocoder uses it to choose a pulse
// train or noise as its excitation, which is how a vocoder gets its
// consonants.
//
// Both run at the host rate, on the dry mono input, before Input Gain:
// what a squelch reacts to is the talker, not how hard the chain is
// being driven.
//------------------------------------------------------------------------

#pragma once

#include "DspBlocks.h"

namespace VocalProcessor {

//------------------------------------------------------------------------
class TalkDetector
{
public:
	/** Open above -42 dBFS, close below -48 dBFS once that has lasted the
	    hang time. Fixed: they are the level of a voice, not a setting. */
	static constexpr double kOpenDb  = -42.0;
	static constexpr double kCloseDb = -48.0;
	static constexpr double kHangMs  = 220.0;

	void setSampleRate (double fs);
	void reset ();

	/** One sample. Returns +1 on the sample talking starts, -1 on the
	    sample it ends, 0 otherwise. */
	int process (double monoDry);

	bool talking () const { return mTalking; }
	/** 0..1, a smoothed version of talking() for noise follow. */
	double presence () const { return mPresence; }

private:
	double mFs = 44100.0;
	EnvelopeFollower mEnv;
	double mOpen = 0.0, mClose = 0.0;
	bool mTalking = false;
	int mHang = 0, mHangSamples = 0;
	double mPresence = 0.0;
	double mUp = 0.0, mDown = 0.0;
};

//------------------------------------------------------------------------
class VoicedDetector
{
public:
	void setSampleRate (double fs);
	void reset ();

	/** One sample; returns the debounced verdict. */
	bool process (double monoDry);
	bool voiced () const { return mVoiced; }

	/** SpyBand's default Voiced Sensitivity. */
	static constexpr double kSensitivity = 0.2;

private:
	double mFs = 44100.0;
	Biquad mLow[2], mHigh[2];
	EnvelopeFollower mLowEnv, mHighEnv;

	// DEVIATION 7 (2) in SpyBand: the verdict changes only once the raw
	// comparison has disagreed with it for this long without a break, so
	// a glottal click in the 5800 Hz band does not flip it once per pitch
	// period.
	static constexpr double kToUnvoicedMs = 3.0;
	static constexpr double kToVoicedMs   = 6.0;
	bool mVoiced = true;
	int mPending = 0;
	int mToUnvoiced = 132, mToVoiced = 265;
};

//------------------------------------------------------------------------
} // namespace VocalProcessor
