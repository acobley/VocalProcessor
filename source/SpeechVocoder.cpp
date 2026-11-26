//------------------------------------------------------------------------
// VocalProcessor - the codec block's speech vocoder
//------------------------------------------------------------------------

#include "SpeechVocoder.h"

#include <algorithm>
#include <cmath>

namespace VocalProcessor {

//------------------------------------------------------------------------
double levinsonDurbin (const double* r, int order, double* k, double* a)
{
	for (int i = 0; i <= order; ++i)
	{
		a[i] = 0.0;
		k[i] = 0.0;
	}
	a[0] = 1.0;
	if (! (r[0] > 0.0))
		return -1.0;

	double tmp[SpeechVocoder::kMaxOrder + 1];
	double err = r[0];
	for (int i = 1; i <= order; ++i)
	{
		double acc = r[i];
		for (int j = 1; j < i; ++j)
			acc += a[j] * r[i - j];
		const double ki = -acc / err;
		k[i] = ki;

		for (int j = 0; j <= i; ++j)
			tmp[j] = a[j];
		a[i] = ki;
		for (int j = 1; j < i; ++j)
			a[j] = tmp[j] + ki * tmp[i - j];

		err *= (1.0 - ki * ki);
		if (! (err > 0.0))
		{
			// Numerically singular: keep what is stable and stop here.
			for (int j = i; j <= order; ++j)
				k[j] = 0.0;
			reflectionToPredictor (k, order, a);
			return 0.0;
		}
	}
	return err;
}

//------------------------------------------------------------------------
void reflectionToPredictor (const double* k, int order, double* a)
{
	double tmp[SpeechVocoder::kMaxOrder + 1];
	for (int i = 0; i <= order; ++i)
		a[i] = 0.0;
	a[0] = 1.0;
	for (int i = 1; i <= order; ++i)
	{
		for (int j = 0; j <= i; ++j)
			tmp[j] = a[j];
		a[i] = k[i];
		for (int j = 1; j < i; ++j)
			a[j] = tmp[j] + k[i] * tmp[i - j];
	}
}

//------------------------------------------------------------------------
void SpeechVocoder::setSampleRate (double fs)
{
	mFs = fs;
	// The integer that brings the host rate nearest 11025 Hz: 44.1 and 48
	// kHz both go by 4, 96 kHz by 9, anything at or below 16.5 kHz not at
	// all.
	mDecimation = std::max (1, static_cast<int> (std::floor (fs / 11025.0 + 0.5)));
	mRate = fs / mDecimation;

	// 4th-order Butterworth at 0.42 of the internal rate: Q 0.541, 1.307.
	const double fc = 0.42 * mRate;
	mDecim[0].setLowPass (fs, fc, 0.5412);
	mDecim[1].setLowPass (fs, fc, 1.3066);
	mInterp[0].setLowPass (fs, fc, 0.5412);
	mInterp[1].setLowPass (fs, fc, 1.3066);

	mInLevel.setTimes (mRate, 50.0, 300.0);
	mOutLevel.setTimes (mRate, 50.0, 300.0);
	mRobotDirty = true;
	reset ();
}

//------------------------------------------------------------------------
void SpeechVocoder::reset ()
{
	for (int i = 0; i < 2; ++i)
	{
		mDecim[i].reset ();
		mInterp[i].reset ();
	}
	mPhase = 0;
	mHeld = 0.0;
	std::fill (mHist.begin (), mHist.end (), 0.0);
	mHistPos = 0;
	mFrameCount = 0;
	for (int i = 0; i <= kMaxOrder; ++i)
	{
		mK[i] = 0.0;
		mLattice[i] = 0.0;
	}
	mGain = 0.0;
	mFrameVoiced = false;
	mPeriod = 100;
	mPulse = 0;
	mNoise.setSeed (0x5EEDu);

	for (int b = 0; b < kMaxBands; ++b)
	{
		mModBand[b][0].reset ();
		mModBand[b][1].reset ();
		mCarBand[b][0].reset ();
		mCarBand[b][1].reset ();
		mBandEnv[b].reset ();
	}
	mSawPhase = 0.0;
	mVoicedMix = 1.0;
	mInLevel.reset ();
	mOutLevel.reset ();
	mMakeUp = 1.0;
}

//------------------------------------------------------------------------
void SpeechVocoder::setSettings (int mode, double frameMs, int order, double robotPitch)
{
	order = std::max (1, std::min (kMaxOrder, order));
	if (mode != mMode || order != mOrder || std::fabs (frameMs - mFrameMs) > 1e-9)
		mRobotDirty = true;
	mMode = mode;
	mFrameMs = frameMs;
	mOrder = order;
	mRobotPitch = robotPitch;
	if (mMode == 1 && mRobotDirty)
		updateRobotFilters ();
}

//------------------------------------------------------------------------
double SpeechVocoder::process (double x, bool voiced)
{
	if (mDecimation == 1)
		return processInternal (x, voiced);

	// Decimate: band-limit, keep every Dth sample.
	const double lp = mDecim[1].process (mDecim[0].process (x));
	double stuffed = 0.0;
	if (mPhase == 0)
	{
		mHeld = processInternal (lp, voiced);
		// Zero-stuffing loses 1/D of the level; put it back.
		stuffed = mHeld * mDecimation;
	}
	if (++mPhase >= mDecimation)
		mPhase = 0;

	// Interpolate: the same filter removes the images.
	return mInterp[1].process (mInterp[0].process (stuffed));
}

//------------------------------------------------------------------------
double SpeechVocoder::processInternal (double s, bool voiced)
{
	mHistPos = (mHistPos + 1) & (kHistory - 1);
	mHist[static_cast<std::size_t> (mHistPos)] = clean (s);

	if (mMode == 1)
		return robot (s, voiced);

	const int frame = std::max (8, static_cast<int> (mFrameMs * 0.001 * mRate + 0.5));
	if (++mFrameCount >= frame)
	{
		mFrameCount = 0;
		analyse (voiced);
	}

	// Excitation.
	double exc;
	if (mFrameVoiced)
	{
		if (++mPulse >= mPeriod)
			mPulse = 0;
		// A unit impulse every P samples has an RMS of 1/sqrt(P).
		exc = (mPulse == 0) ? mGain * std::sqrt (static_cast<double> (mPeriod)) : 0.0;
	}
	else
	{
		// Uniform noise on [-1, 1) has an RMS of 1/sqrt(3).
		exc = mNoise.bipolar () * mGain * 1.7320508;
	}

	// All-pole synthesis as a lattice: always stable for |k| < 1, and the
	// coefficients can switch at a frame boundary without blowing up -
	// which a direct-form filter does not promise.
	double f = exc;
	for (int i = mOrder; i >= 1; --i)
	{
		f -= mK[i] * mLattice[i - 1];
		mLattice[i] = bounded (mLattice[i - 1] + mK[i] * f);
	}
	f = bounded (f);
	mLattice[0] = f;
	return f;
}

//------------------------------------------------------------------------
// One frame of analysis, on the samples just received.
//------------------------------------------------------------------------
void SpeechVocoder::analyse (bool voiced)
{
	const int p = mOrder;
	const int frame = std::max (8, static_cast<int> (mFrameMs * 0.001 * mRate + 0.5));
	const int window = std::min (kHistory, std::max (2 * frame, 256));

	// Hann window, oldest sample first.
	for (int n = 0; n < window; ++n)
	{
		const double w = 0.5 - 0.5 * std::cos (kTwoPi * (n + 0.5) / window);
		mWork[static_cast<std::size_t> (n)] = hist (window - 1 - n) * w;
	}

	double r[kMaxOrder + 1];
	for (int lag = 0; lag <= p; ++lag)
	{
		double acc = 0.0;
		for (int n = lag; n < window; ++n)
			acc += mWork[static_cast<std::size_t> (n)] * mWork[static_cast<std::size_t> (n - lag)];
		r[lag] = acc;
	}

	if (r[0] < 1e-12 * window)
	{
		// Silence: keep the envelope, make no sound.
		mGain = 0.0;
		return;
	}

	// White-noise correction and a 60 Hz Gaussian lag window, the usual
	// conditioning: they keep a pure tone from producing poles on the
	// unit circle.
	r[0] *= 1.0001;
	for (int lag = 1; lag <= p; ++lag)
	{
		const double x = kTwoPi * 60.0 * lag / mRate;
		r[lag] *= std::exp (-0.5 * x * x);
	}

	double k[kMaxOrder + 1], a[kMaxOrder + 1];
	levinsonDurbin (r, p, k, a);

	// Quantise as a low-bitrate codec must: 31 levels in the arcsine
	// domain (where the steps are even in perceptual terms), and never
	// quite to the unit circle.
	for (int i = 1; i <= p; ++i)
	{
		const double q = std::floor (std::asin (clampd (k[i], -1.0, 1.0)) / (kPi * 0.5) * 15.0 + 0.5) / 15.0;
		k[i] = clampd (std::sin (q * kPi * 0.5), -0.985, 0.985);
	}
	reflectionToPredictor (k, p, a);

	// The residual over the frame just finished sets the gain.
	double energy = 0.0;
	for (int n = 0; n < frame; ++n)
	{
		double e = hist (n);
		for (int i = 1; i <= p; ++i)
			e += a[i] * hist (n + i);
		energy += e * e;
	}
	mGain = std::sqrt (energy / frame);

	// Pitch, from the centre-clipped residual's autocorrelation - only
	// when the detector says voiced, since nothing else needs it.
	bool pitched = false;
	if (voiced)
	{
		const int pw = kPitchWindow;
		double peak = 0.0;
		for (int n = 0; n < pw; ++n)
		{
			double e = hist (pw - 1 - n);
			for (int i = 1; i <= p; ++i)
				e += a[i] * hist (pw - 1 - n + i);
			mWork[static_cast<std::size_t> (n)] = e;
			peak = std::max (peak, std::fabs (e));
		}
		const double clip = 0.3 * peak;
		double r0 = 0.0;
		for (int n = 0; n < pw; ++n)
		{
			double& e = mWork[static_cast<std::size_t> (n)];
			e = (e > clip) ? e - clip : (e < -clip ? e + clip : 0.0);
			r0 += e * e;
		}
		if (r0 > 0.0)
		{
			const int minLag = std::max (2, static_cast<int> (mRate / 400.0));
			const int maxLag = std::min (pw / 2, static_cast<int> (mRate / 60.0));
			double best = 0.0;
			int bestLag = mPeriod;
			for (int lag = minLag; lag <= maxLag; ++lag)
			{
				double acc = 0.0;
				for (int n = lag; n < pw; ++n)
					acc += mWork[static_cast<std::size_t> (n)] * mWork[static_cast<std::size_t> (n - lag)];
				if (acc > best)
				{
					best = acc;
					bestLag = lag;
				}
			}
			if (best / r0 > 0.25)
			{
				pitched = true;
				mPeriod = bestLag;
			}
		}
	}
	mFrameVoiced = pitched;

	for (int i = 0; i <= kMaxOrder; ++i)
		mK[i] = (i >= 1 && i <= p) ? k[i] : 0.0;
}

//------------------------------------------------------------------------
// Robot: SpyBand's filter bank as a channel vocoder.
//------------------------------------------------------------------------
void SpeechVocoder::updateRobotFilters ()
{
	mRobotDirty = false;
	mBands = std::max (4, std::min (kMaxBands, mOrder));
	const double lo = 150.0;
	const double hi = std::min (4500.0, 0.4 * mRate);
	const double ratio = std::pow (hi / lo, 1.0 / (mBands - 1));
	const double bwOctaves = std::log2 (ratio);
	const double q = 1.0 / (2.0 * std::sinh (std::log (2.0) / 2.0 * bwOctaves));

	for (int b = 0; b < mBands; ++b)
	{
		const double f = lo * std::pow (ratio, b);
		for (int s = 0; s < 2; ++s)
		{
			mModBand[b][s].setBandPass (mRate, f, q);
			mCarBand[b][s].setBandPass (mRate, f, q);
		}
		// Attack 2 ms; Frame is the release, so a long frame smears.
		mBandEnv[b].setTimes (mRate, 2.0, mFrameMs);
	}
}

double SpeechVocoder::robot (double s, bool voiced)
{
	if (mRobotDirty)
		updateRobotFilters ();

	// The carrier: a PolyBLEP sawtooth while voiced, noise while not,
	// crossfaded over about 5 ms so a consonant does not click.
	const double dt = mRobotPitch / mRate;
	mSawPhase += dt;
	if (mSawPhase >= 1.0)
		mSawPhase -= 1.0;
	double saw = 2.0 * mSawPhase - 1.0;
	{
		double t = mSawPhase;
		if (t < dt)
		{
			t /= dt;
			saw -= t + t - t * t - 1.0;
		}
		else if (t > 1.0 - dt)
		{
			t = (t - 1.0) / dt;
			saw -= t * t + t + t + 1.0;
		}
	}
	const double target = voiced ? 1.0 : 0.0;
	mVoicedMix += (target - mVoicedMix) * (1.0 - std::exp (-1.0 / (0.005 * mRate)));
	const double carrier = mVoicedMix * saw + (1.0 - mVoicedMix) * mNoise.bipolar () * 0.8;

	double out = 0.0;
	for (int b = 0; b < mBands; ++b)
	{
		const double m = mModBand[b][1].process (mModBand[b][0].process (s));
		const double env = mBandEnv[b].process (m);
		const double c = mCarBand[b][1].process (mCarBand[b][0].process (carrier));
		out += c * env;
	}

	// Level match: a channel vocoder's output depends on the carrier's
	// spectrum, not the voice's level, so it is brought back to the
	// voice's level by two slow followers.
	const double in = mInLevel.process (s);
	const double raw = mOutLevel.process (out);
	const double want = (raw > 1e-9) ? clampd (in / raw, 0.0, 40.0) : mMakeUp;
	mMakeUp += (want - mMakeUp) * 0.001;
	return bounded (out * mMakeUp);
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
