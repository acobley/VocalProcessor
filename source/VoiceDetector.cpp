//------------------------------------------------------------------------
// VocalProcessor - talk and voiced/unvoiced detectors
//------------------------------------------------------------------------

#include "VoiceDetector.h"

namespace VocalProcessor {

//------------------------------------------------------------------------
void TalkDetector::setSampleRate (double fs)
{
	mFs = fs;
	mEnv.setTimes (fs, 1.0, 60.0);
	mOpen = dbToGain (kOpenDb);
	mClose = dbToGain (kCloseDb);
	mHangSamples = static_cast<int> (kHangMs * 0.001 * fs);
	// Presence rises in 15 ms and falls in 150 ms.
	mUp = 1.0 - std::exp (-1.0 / (0.015 * fs));
	mDown = 1.0 - std::exp (-1.0 / (0.150 * fs));
	reset ();
}

void TalkDetector::reset ()
{
	mEnv.reset ();
	mTalking = false;
	mHang = 0;
	mPresence = 0.0;
}

int TalkDetector::process (double monoDry)
{
	const double e = mEnv.process (monoDry);
	int edge = 0;

	if (! mTalking)
	{
		if (e > mOpen)
		{
			mTalking = true;
			mHang = mHangSamples;
			edge = +1;
		}
	}
	else
	{
		if (e >= mClose)
			mHang = mHangSamples;
		else if (--mHang <= 0)
		{
			mTalking = false;
			edge = -1;
		}
	}

	const double target = mTalking ? 1.0 : 0.0;
	mPresence += (target - mPresence) * (mTalking ? mUp : mDown);
	mPresence = clean (mPresence);
	return edge;
}

//------------------------------------------------------------------------
// SpyBand's filters were cookbook biquads with a one-octave bandwidth
// alpha; this is the Q that alpha corresponds to at each corner.
//------------------------------------------------------------------------
namespace {

double octaveQ (double fs, double f)
{
	const double w = kTwoPi * f / fs;
	const double alpha = std::sin (w) * std::sinh (std::log (2.0) / 2.0 * 1.0 * w / std::sin (w));
	return std::sin (w) / (2.0 * alpha);
}

} // namespace

void VoicedDetector::setSampleRate (double fs)
{
	mFs = fs;
	// At a host rate below 11.6 kHz the 5800 Hz corner is past Nyquist;
	// the biquad clamps it to 0.49 fs, and the detector then compares low
	// against the top of what there is - the best it can do.
	for (int i = 0; i < 2; ++i)
	{
		mLow[i].setLowPass (fs, 600.0, octaveQ (fs, 600.0));
		mHigh[i].setHighPass (fs, 5800.0, octaveQ (fs, std::min (5800.0, fs * 0.45)));
	}
	// SpyBand's detector ran on the main envelope constants, whose
	// defaults were 13.5 ms attack and 6 ms release.
	mLowEnv.setTimes (fs, 13.5, 6.0);
	mHighEnv.setTimes (fs, 13.5, 6.0);
	mToUnvoiced = static_cast<int> (kToUnvoicedMs * 0.001 * fs + 0.5);
	mToVoiced = static_cast<int> (kToVoicedMs * 0.001 * fs + 0.5);
	reset ();
}

void VoicedDetector::reset ()
{
	for (int i = 0; i < 2; ++i)
	{
		mLow[i].reset ();
		mHigh[i].reset ();
	}
	mLowEnv.reset ();
	mHighEnv.reset ();
	mVoiced = true;
	mPending = 0;
}

bool VoicedDetector::process (double in)
{
	const double low = mLowEnv.process (mLow[1].process (mLow[0].process (in)));
	const double high = mHighEnv.process (mHigh[1].process (mHigh[0].process (in)));

	const bool raw = (low * kSensitivity) > high;

	if (raw == mVoiced)
		mPending = 0;
	else if (++mPending >= (mVoiced ? mToUnvoiced : mToVoiced))
	{
		mVoiced = raw;
		mPending = 0;
	}
	return mVoiced;
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
