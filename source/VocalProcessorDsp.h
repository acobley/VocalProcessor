//------------------------------------------------------------------------
// VocalProcessor - the chain
//
//   Input -> Pre-filter -> Leveller -> Drive -> Modulator -> Codec
//         -> Transmission -> (+ Noise & squelch) -> Speaker -> Post-filter
//         -> Space -> Output (width, mix with the clean dry path, trim)
//
// The order follows how these sounds happen: a voice is shaped and
// squeezed by a transmitter, damaged on the way, picked up with the
// channel's own noise, then played through a small speaker in a room.
// Noise joins after the transmission and before the speaker, so the
// speaker colours the hiss the way a real set colours its own.
//
// Stereo in, stereo out, the chain run per channel. Detectors (the talk
// gate, the voiced detector) and the leveller's side-chain are linked:
// every device here is mono, so the two channels are one voice.
//
// EVERY BLOCK IS SKIPPED, NOT MERELY SET TO UNITY, AT ITS NEUTRAL VALUE.
// A biquad at 0 dB is not bit-identical to a wire, and neither is a
// mid/side matrix at 100 % width. The default patch is a pass-through to
// the bit, and tests/DspTests.cpp holds every block to that.
//
// NO SDK HEADER MAY ENTER THIS FILE. It builds and runs standalone with
// c++ -std=c++17, which is how its numbers are tested before anything is
// built.
//------------------------------------------------------------------------

#pragma once

#include "DspBlocks.h"
#include "SpeakerIr.h"
#include "SpeechVocoder.h"
#include "VocalProcessorParams.h"
#include "VoiceDetector.h"

#include <complex>
#include <initializer_list>
#include <vector>

namespace VocalProcessor {

//------------------------------------------------------------------------
/** The Niemitalo 90-degree phase-difference network: two chains of four
    second-order allpasses whose outputs stay a quarter-cycle apart from
    about 15 Hz to within a whisker of Nyquist. The frequency shifter's
    analytic signal. */
class Hilbert
{
public:
	void reset ();
	void process (double x, double& i, double& q);

private:
	struct Section
	{
		double c = 0.0, x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
		double run (double x)
		{
			const double y = c * (x + y2) - x2;
			x2 = x1; x1 = x;
			y2 = y1; y1 = bounded (y);
			return y;
		}
	};
	Section mA[4], mB[4];
	double mDelayed = 0.0;
	bool mInit = false;
};

//------------------------------------------------------------------------
class Dsp
{
public:
	static constexpr int kControlBlock = 32;   // samples per control-rate step
	static constexpr int kMaxChannels = 2;

	Dsp ();
	~Dsp ();   // defined where Channel is complete
	Dsp (const Dsp&) = delete;
	Dsp& operator= (const Dsp&) = delete;

	/** Allocates every delay line. Call from setupProcessing, never from
	    process. */
	void setSampleRate (double fs);
	double sampleRate () const { return mFs; }

	/** Clears every filter, delay, envelope and random generator, and
	    snaps every smoother to its target, so two runs from reset() are
	    identical. */
	void reset ();

	/** Target values, in INTERNAL units (see VocalProcessorParams.h).
	    Smoothed parameters glide there; stepped ones jump. Out-of-range
	    ids are ignored. */
	void setParameter (ParamID id, double internalValue);
	void setNormalized (ParamID id, double normalized);
	double parameter (ParamID id) const;

	/** Jump every smoother to its target now - after a preset load in the
	    tests, or a state load before playback. */
	void snapToTargets ();

	void setBypass (bool bypass) { mBypass = bypass; }

	/** The speaker IR to use (null for none). The kernel must outlive its
	    use: it is in use until irSettled() says the switch is done. A
	    kernel built at another rate is ignored. Switching while the IR is
	    heard fades to the model and back (5 ms each way). */
	void setIr (const IrKernel* kernel) { mIrNext = kernel; }
	bool irSettled () const { return mIr == mIrNext; }
	/** Switch to the asked-for IR now, without a fade - only while no
	    audio runs. */
	void applyIrNow () { mIr = mIrNext; mIrRunning = false; mIrFade.gain = 0.0; }

	/** `in` may be null (silence in) and so may any channel pointer.
	    Channels beyond the second are left alone. Never allocates. */
	void process (const float* const* in, int inChannels,
	              float* const* out, int outChannels, int frames);

	/** How long the chain can ring after the input stops: the echo at
	    full feedback is the longest. */
	double tailSeconds () const { return 6.0; }

	/** For the tests. */
	bool talking () const { return mTalk.talking (); }

private:
	struct Channel;

	void controlStep ();
	void updateCoefficients ();
	bool changed (std::initializer_list<int> ids);
	double sm (int id) const { return mSmooth[id].value (); }
	int stepped (int id) const { return static_cast<int> (mSmooth[id].target () + 0.5); }

	double shape (int curve, double x) const;
	/** The curve's antiderivative, for first-order ADAA. */
	static double shapeIntegral (int curve, double x);
	void noiseSample (double& addL, double& addR);

	double mFs = 44100.0;
	double mSmoothK = 0.05;
	bool mBypass = false;
	double mBypassMix = 0.0;
	double mBypassStep = 0.0;

	Smoother mSmooth[kNumParams];
	double mSpan[kNumParams];
	double mLast[kNumParams];
	bool mForceCoeffs = true;

	// The previous control step's gains, for per-sample ramps.
	double mInGain0 = 1.0, mInGain1 = 1.0;
	double mTrim0 = 1.0, mTrim1 = 1.0;
	double mMix0 = 1.0, mMix1 = 1.0;
	double mWidth0 = 1.0, mWidth1 = 1.0;

	// Activity, decided once per control step.
	bool mLowCutOn = false, mHighCutOn = false, mHonkOn = false;
	bool mLevellerOn = false, mDriveOn = false, mModOn = false, mShiftOn = false;
	bool mVocoderOn = false, mRateOn = false, mBitsOn = false;
	bool mFadeOn = false, mNotchOn = false, mDropoutsOn = false, mWobbleOn = false;
	bool mNoiseOn = false, mSpeakerOn = false, mHornOn = false;
	// The feedback howl: on while Howl is up, and its loop state cleared
	// whenever it starts from Off.
	bool mHowlOn = false, mHowlRunning = false;
	double mHowlDelay = 1.0;
	/** The speaker is inside the howl loop, so the loop is scaled by the
	    largest gain that band and speaker make together anywhere: then
	    Howl means the same with any speaker, a quiet loop still dies, and
	    a speaker weak at the pitch is made up (by at most 18 dB). */
	double mHowlNorm = 1.0;
	void updateHowlNorm ();
	double mHowlKey[11] = { -1.0 };
	EnvelopeFollower mHowlEnv;
	bool mPostLowOn = false, mPostHighOn = false, mEchoOn = false, mRoomOn = false;
	int mLowSlope = 1, mHighSlope = 1;

	// Shared (mono) state.
	TalkDetector mTalk;
	VoicedDetector mVoiced;
	bool mIsVoiced = true;
	EnvelopeFollower mLevelDetector;
	double mLevMakeUpDb = 0.0;
	double mCarrierPhase = 0.0, mShiftPhase = 0.0;
	double mCodecPhase = 0.0;
	SmoothRandom mFadeLfo, mNotchLfo;
	double mFadeValue = 0.0, mNotchValue = 0.0;
	Random mDropRng { 0xD509u };
	int mDropRemaining = 0;
	double mDropGain = 1.0;
	EnvelopeFollower mDropEnv;   // the level a noise-filled dropout replaces
	int mHoldLength = 1;
	double mWobblePhase = 0.0;

	// Noise layer, shared parts.
	double mHumPhase = 0.0, mWhistlePhase = 0.0, mBeepPhase = 0.0;
	SmoothRandom mDriftLfo;
	Random mKeyRng { 0x6E7u };
	bool mKeyOn = false;
	int mKeyRemaining = 0;
	double mKeyEnv = 0.0;
	int mBeepRemaining = 0, mBeepLength = 1;
	double mBeepFreq = 1000.0;
	bool mTailPending = false;
	int mTailRemaining = 0, mTailLength = 1;

	// Drive's dB values, per control step.
	double mDriveGain = 1.0, mDriveMakeUp = 1.0, mTiltLow = 1.0, mTiltHigh = 1.0;
	// Drive's own fade: the oversampled curve trails the dry signal by a
	// few samples, so switching it in or out is a 5 ms crossfade.
	double mDriveFade = 0.0;
	bool mDriveRunning = false;
	double mHumGain = 0.0, mHissGain = 0.0, mCrackleGain = 0.0, mWhistleGain = 0.0;
	double mTailGain = 0.0, mBeepGain = 0.0, mEchoGain = 0.0;
	double mHornDelay = 0.0, mHornNorm = 1.0, mEchoDelay = 0.0;
	double mQuantLevels = 0.0, mMu = 0.0;
	bool mCodecAa = false;

	// 5 ms fades for the blocks whose "Off" is the end of a glide.
	BlockFade mLowCutFade, mHighCutFade, mCodecFade, mPostLowFade, mPostHighFade;
	// The frequency shifter's 0 Hz is not a wire either: its Hilbert pair
	// is two allpass chains, so even unshifted it is a phase-smeared copy.
	BlockFade mShiftFade;
	bool mShiftWant = false;

	// The speaker IR: the kernel in use, the one asked for, and the fade
	// between the modelled speaker and the IR.
	const IrKernel* mIr = nullptr;
	const IrKernel* mIrNext = nullptr;
	BlockFade mIrFade;
	bool mIrWant = false, mIrRunning = false;
	bool usableIr (const IrKernel* k) const { return k != nullptr && ! k->empty () && k->sampleRate () == mFs; }
	bool mCodecAaRun = false;    // the anti-alias filters stay in while the codec fades out
	bool mLowCutWant = false, mHighCutWant = false, mCodecWant = false;
	bool mPostLowWant = false, mPostHighWant = false;
	void offEnds ();
	void settleFades ();
	double mBlockFadeStep = 0.0;

	// Echo time does not glide - a gliding delay is a pitch sweep. It
	// crossfades from the tap it has to the one asked for.
	double mEchoTapA = 0.0, mEchoTapB = 0.0, mEchoTapMix = 0.0;
	bool mEchoTapMoving = false;
	double mEchoTapStep = 0.0;

	std::vector<Channel> mCh;
};

//------------------------------------------------------------------------
/** WHAT THE PROCESSOR RUNS: two Dsps and a crossfade between them.

    A preset change sets every parameter at once. Gliding them all from
    one patch to the other clicked in 54 of the 210 preset-to-preset
    switches (up to 24 dB over either preset's own output): stepped
    settings jump, blocks change their structure, delays and tails belong
    to the old patch. So the incoming preset gets its own Dsp, warmed on
    the last 50 ms of input, and the output crossfades to it over 30 ms
    while the old one carries on as it was. Then the old one goes quiet.

    A preset asked for while a crossfade is running waits for it to end
    (at most 30 ms); a parameter moved meanwhile lands on the newest
    patch. SDK-free, like Dsp, and never allocates outside setSampleRate. */
class Engine
{
public:
	static constexpr int kChunk = 256;   // the crossfade runs in chunks of this

	/** Allocates. */
	void setSampleRate (double fs);
	void reset ();

	/** A single parameter: to the live patch (and any preset waiting). */
	void setNormalized (ParamID id, double normalized);
	void setBypass (bool bypass);
	/** The speaker IR, to both patches. See Dsp::setIr. */
	void setIr (const IrKernel* kernel) { for (auto& d : mDsp) d.setIr (kernel); }
	bool irSettled () const { return mDsp[0].irSettled () && mDsp[1].irSettled (); }
	void applyIrNow () { for (auto& d : mDsp) d.applyIrNow (); }

	/** Every parameter, normalised - a preset. Crossfades if audio has
	    run since the last reset, otherwise applies at once. */
	void changePreset (const double* normalized);

	void process (const float* const* in, int inChannels,
	              float* const* out, int outChannels, int frames);

	double tailSeconds () const { return mDsp[mLive].tailSeconds (); }

	/** The crossfade time; 0 restores the plain glide (the tests' negative
	    control). */
	void setCrossfadeMs (double ms);
	bool crossfading () const { return mFadeLeft > 0; }
	Dsp& live () { return mDsp[mLive]; }

private:
	void start (const double* normalized);
	void processChunk (const float* const* in, int inChannels,
	                   float* const* out, int outChannels, int frames);

	Dsp mDsp[2];
	int mLive = 0;
	double mFs = 44100.0;
	double mFadeMs = 30.0;
	int mFadeLength = 1, mFadeLeft = 0;
	bool mBypass = false;
	bool mHasRun = false;

	double mPending[kNumParams];
	bool mHasPending = false;

	// The last 50 ms of input, per channel, for warming the
	// incoming patch.
	std::vector<float> mHistory[2];
	int mHistoryPos = 0;
	bool mHistoryFull = false;
	std::vector<float> mWarm[2], mScratch[2], mOld[2];
};

//------------------------------------------------------------------------
/** THE PANEL'S RESPONSE SCREEN: the gain, in dB, of the chain's linear
    filters - pre-filter, honk, speaker (blended by its Amount),
    post-filter, plus input gain and trim - at each of `freqs`, for the
    INTERNAL parameter values `p` (indexed by Param). It designs its
    filters with the same functions the chain does, so the picture is the
    sound's. Drive, codec, noise and space are not linear, and are not in
    it. With Speaker Type at IR and `irResponse` given (the IR's response
    at each of `freqs`, see SpeakerIr.h), that stands in for the modelled
    speaker. SDK-free, so the tests can check it against the chain. */
void chainResponse (const double* p, double fs, const double* freqs, int count, double* outDb,
                    const std::complex<double>* irResponse = nullptr);

//------------------------------------------------------------------------
} // namespace VocalProcessor
