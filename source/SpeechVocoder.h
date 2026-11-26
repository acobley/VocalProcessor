//------------------------------------------------------------------------
// VocalProcessor - the codec block's speech vocoder
//
// Two modes, one control set (Amount, Frame, Order):
//
// LPC - the low-bitrate digital radio and mobile-phone sound. Every frame
// the voice is analysed into an all-pole spectral envelope (autocorrelation
// and Levinson-Durbin), the reflection coefficients are quantised coarsely
// the way a low-bitrate codec has to, and the voice is rebuilt from that
// envelope driven by a pulse train at the detected pitch (voiced) or by
// noise (unvoiced). The envelope steps once per frame, uninterpolated -
// that step is the "watery" artefact, and Frame sets how coarse it is.
// Order is the number of poles.
//
// Robot - SpyBand's filter bank, played by a fixed-pitch buzz: a channel
// vocoder. Order becomes the number of bands, Frame the envelope release,
// and Robot Pitch the buzz. The bandpass filters are SpyBand's constant
// 0 dB-peak cookbook bands, two cascaded per band (its "Medium" slope),
// and the followers are its envelope follower.
//
// Both modes run at a reduced internal rate of about 11 kHz - the rate a
// speech codec works at, and where an order-10 envelope means what it
// means in LPC-10 - reached by an integer decimation with a 4th-order
// Butterworth either side. Neither adds latency: the analysis frame that
// shapes the output is always the one just finished.
//
// One instance per channel. SDK-free.
//------------------------------------------------------------------------

#pragma once

#include "DspBlocks.h"

#include <vector>

namespace VocalProcessor {

//------------------------------------------------------------------------
/** Levinson-Durbin on autocorrelation r[0..order]. Writes the reflection
    coefficients k[1..order] and the predictor a[0..order], a[0] = 1,
    for A(z) = 1 + sum a[i] z^-i. Returns the final prediction error, or
    a negative value if r[0] is not positive. Public for the tests. */
double levinsonDurbin (const double* r, int order, double* k, double* a);

/** a[] from k[] (the "step-up" recursion), same conventions. */
void reflectionToPredictor (const double* k, int order, double* a);

//------------------------------------------------------------------------
class SpeechVocoder
{
public:
	static constexpr int kMaxOrder = 20;
	static constexpr int kMaxBands = 20;
	static constexpr int kHistory = 1024;     // internal samples kept for analysis
	static constexpr int kPitchWindow = 512;

	void setSampleRate (double fs);
	void reset ();

	/** Control rate. Cheap when nothing changed. */
	void setSettings (int mode, double frameMs, int order, double robotPitch);

	/** One host-rate sample in, the vocoded sample out (the wet signal
	    only - the caller blends by Amount). `voiced` is the
	    VoicedDetector's verdict on the dry input. */
	double process (double x, bool voiced);

	int decimation () const { return mDecimation; }
	double internalRate () const { return mRate; }

	/** The last analysis, for the tests. */
	bool lastFrameVoiced () const { return mFrameVoiced; }
	int lastPeriod () const { return mPeriod; }

private:
	double processInternal (double s, bool voiced);
	void analyse (bool voiced);
	double robot (double s, bool voiced);
	void updateRobotFilters ();

	double hist (int back) const { return mHist[static_cast<std::size_t> ((mHistPos - back) & (kHistory - 1))]; }

	double mFs = 44100.0;
	double mRate = 11025.0;
	int mDecimation = 4;
	int mPhase = 0;
	Biquad mDecim[2], mInterp[2];
	double mHeld = 0.0;

	int mMode = 0;
	double mFrameMs = 20.0;
	int mOrder = 10;
	double mRobotPitch = 100.0;
	bool mRobotDirty = true;

	// LPC
	std::vector<double> mHist = std::vector<double> (kHistory, 0.0);
	int mHistPos = 0;
	int mFrameCount = 0;
	double mK[kMaxOrder + 1] = { 0.0 };     // the synthesis coefficients in use
	double mLattice[kMaxOrder + 1] = { 0.0 };
	double mGain = 0.0;
	bool mFrameVoiced = false;
	int mPeriod = 100;
	int mPulse = 0;
	Random mNoise { 0x5EEDu };
	std::vector<double> mWork = std::vector<double> (kHistory, 0.0);

	// Robot
	int mBands = 10;
	Biquad mModBand[kMaxBands][2], mCarBand[kMaxBands][2];
	EnvelopeFollower mBandEnv[kMaxBands];
	double mSawPhase = 0.0;
	double mVoicedMix = 1.0;
	EnvelopeFollower mInLevel, mOutLevel;
	double mMakeUp = 1.0;
};

//------------------------------------------------------------------------
} // namespace VocalProcessor
