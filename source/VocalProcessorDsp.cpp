//------------------------------------------------------------------------
// VocalProcessor - the chain
//------------------------------------------------------------------------

#include "VocalProcessorDsp.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <limits>

namespace VocalProcessor {

namespace {

//------------------------------------------------------------------------
// THE MODULATOR'S SQUARE CARRIER, band-limited (6 Dec 2026). Carrier Shape
// blends a sine towards tanh (20 sin) / tanh (20), a square with soft
// edges. Made by evaluating that curve per sample, its harmonics ran past
// Nyquist and folded back: -22 dB of alias with a 3 kHz carrier. It is now
// summed from its own odd sine harmonics instead, those that fit: below
// 0.40 fs at full weight, faded out by 0.45 fs (a raised cosine, so a
// sweeping carrier does not tick as a harmonic crosses). The coefficients
// are the curve's exact Fourier series, taken once; they fall off
// geometrically, so stopping where they drop under -110 dB re the
// fundamental changes nothing audible even for a 0.1 Hz carrier.
//------------------------------------------------------------------------
struct CarrierSeries
{
	static constexpr int kMax = 400;   // odd harmonics 1, 3 .. 2 kMax - 1
	double b[kMax];
	int count = 0;

	CarrierSeries ()
	{
		// b_n = (4 / pi) * integral over [0, pi/2] of f(t) sin (n t) dt,
		// for an odd, half-wave-symmetric f. Simpson's rule, finely.
		const int steps = 16384;
		const double h = (kPi / 2.0) / steps, norm = std::tanh (20.0);
		for (int k = 0; k < kMax; ++k)
		{
			const int n = 2 * k + 1;
			double acc = 0.0;
			for (int i = 0; i <= steps; ++i)
			{
				const double t = i * h;
				const double w = (i == 0 || i == steps) ? 1.0 : (i % 2 ? 4.0 : 2.0);
				acc += w * std::tanh (20.0 * std::sin (t)) / norm * std::sin (n * t);
			}
			b[k] = (4.0 / kPi) * acc * h / 3.0;
		}
		count = kMax;
		while (count > 1 && std::fabs (b[count - 1]) < 3e-6 * std::fabs (b[0]))
			--count;
	}
};

const CarrierSeries& carrierSeries ()
{
	static const CarrierSeries s;
	return s;
}

/** The band-limited square at phase `phase` (radians), for a carrier of
    `freq` Hz at `fs`. */
double squareCarrier (double phase, double freq, double fs)
{
	const CarrierSeries& c = carrierSeries ();
	const double full = 0.40 * fs, gone = 0.45 * fs;
	const double s1 = std::sin (phase), twoCos2 = 2.0 * std::cos (2.0 * phase);
	double prev = -s1, cur = s1;   // sin (-t), sin (t)
	double sum = 0.0;
	for (int k = 0; k < c.count; ++k)
	{
		const double f = (2 * k + 1) * freq;
		if (f >= gone)
			break;
		const double w = (f <= full) ? 1.0 : 0.5 + 0.5 * std::cos (kPi * (f - full) / (gone - full));
		sum += w * c.b[k] * cur;
		const double next = twoCos2 * cur - prev;   // sin ((n + 2) t)
		prev = cur;
		cur = next;
	}
	return sum;
}

// Butterworth section Qs for each slope; the LAST is the highest, and is
// the one Corner Resonance lifts.
const double kQs12[] = { 0.70710678 };
const double kQs24[] = { 0.54119610, 1.30656296 };
const double kQs48[] = { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };

int sectionsFor (int slope)
{
	switch (slope)
	{
		case kSlope6:  return 1;
		case kSlope12: return 1;
		case kSlope24: return 2;
		default:       return 4;
	}
}

const double* qsFor (int slope)
{
	switch (slope)
	{
		case kSlope24: return kQs24;
		case kSlope48: return kQs48;
		default:       return kQs12;
	}
}

//------------------------------------------------------------------------
// FILTER DESIGN, shared by the chain and by chainResponse() - so the
// curve on the panel's screen is drawn from the very coefficients the
// sound is made with.
//------------------------------------------------------------------------
void designCut (Biquad* sections, bool lowPass, int slope, double fs, double f, double res)
{
	const int n = sectionsFor (slope);
	const double* qs = qsFor (slope);
	for (int s = 0; s < n; ++s)
	{
		const double q = qs[s] * (s == n - 1 ? 1.0 + 5.0 * res : 1.0);
		if (slope == kSlope6)
			lowPass ? sections[s].setLowPass1 (fs, f) : sections[s].setHighPass1 (fs, f);
		else
			lowPass ? sections[s].setLowPass (fs, f, q) : sections[s].setHighPass (fs, f, q);
	}
}

/** Cone resonance falls as the cone grows: 160 Hz for 10 cm, 80 Hz for
    20 cm, 400 Hz for a 4 cm earpiece. The box raises its Q, as a sealed
    enclosure does, and adds a boxy peak. Modes add two uneven peaks. */
void designSpeaker (Biquad& high, Biquad& boxPeak, Biquad* modePeaks, Biquad& low,
                    double fs, double size, double box, double modes)
{
	const double fr = 1600.0 / size;
	const double fb = 5000.0 / size;
	const double fhi = 9000.0 * std::pow (10.0 / size, 0.4);
	const double fm = 9000.0 / std::pow (size, 0.6);
	high.setHighPass (fs, fr, 0.9 + 1.1 * box);
	boxPeak.setPeak (fs, fb, 1.4, 9.0 * box);
	low.setLowPass (fs, fhi, 0.8);
	modePeaks[0].setPeak (fs, fm, 3.0 + 5.0 * modes, 10.0 * modes);
	modePeaks[1].setPeak (fs, fm * 1.83, 3.0 + 5.0 * modes, 7.0 * modes);
}

// Niemitalo's coefficients, squared when used.
const double kHilbertA[4] = { 0.6923878, 0.9360654322959, 0.9882295226860, 0.9987488452737 };
const double kHilbertB[4] = { 0.4021921162426, 0.8561710882420, 0.9722909545651, 0.9952884791278 };

// The small room: four combs and two allpasses per channel, Schroeder's
// layout at living-room scale. The right channel's delays are stretched a
// little so the room has some width when Width allows it.
const double kCombMs[4] = { 11.73, 13.53, 15.19, 17.39 };
const double kAllpassMs[2] = { 4.1, 1.37 };

constexpr double kHoldMs = 20.0;           // dropout "hold" repeats this much
constexpr double kMaxWobbleDelayMs = 70.0; // 2 x (2 % / (2 pi 0.1 Hz)) and a margin
constexpr double kMaxEchoMs = 850.0;
constexpr double kMaxHornMs = 7.0;         // 100 cm, there and back, at 343 m/s

// The feedback howl. The loop is the horn's sound reaching its own mic:
// about 6 ms round, rounded to a whole number of periods of Howl Pitch so
// the loop's tooth lands on it. A 0 dB-peak band at the pitch (Q 4) picks
// that tooth. The loop gain rides on the voice: kHowlQuiet x sqrt(Howl)
// with no voice, up to (kHowlQuiet + kHowlPush) x sqrt(Howl) on a loud
// syllable - past 1 from Howl 55 %, so loud words tip it into a howl and
// it dies within about a quarter second once they stop (at 0.75 a 6 ms
// pass loses 2.5 dB). A soft limiter INSIDE the loop holds the ring under
// kHowlCeiling (-6 dBFS) however long it is fed: it cannot run away.
constexpr double kHowlLoopMs = 6.0;
constexpr double kMaxHowlMs = 12.0;        // 6 ms plus a period at 500 Hz, and room
constexpr double kHowlQ = 4.0;
constexpr double kHowlQuiet = 0.75;
constexpr double kHowlPush = 0.6;
constexpr double kHowlVoiceRef = 0.08;     // a voice at -22 dBFS pushes it fully
constexpr double kHowlCeiling = 0.5;
constexpr double kBeepMs = 150.0;
constexpr double kDitMs = 70.0;
constexpr double kLevellerRefDb = -12.0;   // full make-up at this input level

} // namespace

//------------------------------------------------------------------------
void Hilbert::reset ()
{
	for (int i = 0; i < 4; ++i)
	{
		mA[i] = Section ();
		mB[i] = Section ();
		mA[i].c = kHilbertA[i] * kHilbertA[i];
		mB[i].c = kHilbertB[i] * kHilbertB[i];
	}
	mDelayed = 0.0;
	mInit = true;
}

void Hilbert::process (double x, double& i, double& q)
{
	if (! mInit)
		reset ();
	double a = x;
	for (auto& s : mA)
		a = s.run (a);
	double b = mDelayed;
	mDelayed = x;
	for (auto& s : mB)
		b = s.run (b);
	i = a;
	q = b;
}

//------------------------------------------------------------------------
// Per-channel state. Every block's memory for one channel lives here.
//------------------------------------------------------------------------
struct Dsp::Channel
{
	Biquad lowCut[4], highCut[4], honk;
	Biquad dcBlock;
	OnePoleLowPass tiltPre, tiltPost;
	EnvelopeFollower sag;
	HalfBand osUp1, osUp2, osDown1, osDown2;   // the drive's 4x
	double adaaPrev = 0.0, adaaPrevF = 0.0, adaaG = 0.0, adaaB = 0.0;
	int adaaCurve = -1;
	void resetDrive ()
	{
		dcBlock.reset ();
		tiltPre.reset ();
		tiltPost.reset ();
		osUp1.reset (); osUp2.reset (); osDown1.reset (); osDown2.reset ();
		adaaPrev = adaaPrevF = adaaG = adaaB = 0.0;
		adaaCurve = -1;
	}
	Hilbert hilbert;
	SpeechVocoder vocoder;
	Biquad aaPre[2], aaPost[2];
	double held = 0.0;
	Biquad notch[2];
	std::vector<double> hold;
	int holdPos = 0;
	DelayLine wobble;
	Random noise;
	OnePoleLowPass hissDark, hissBright;
	double crackle = 0.0;
	Biquad tailBand;
	Biquad spkHigh, spkBox, spkMode[2], spkLow, rattleHigh;
	DelayLine horn;
	OnePoleLowPass hornDamp;
	DelayLine howl;
	Biquad howlBand;
	IrConvolver ir;
	void resetHowl () { howl.reset (); howlBand.reset (); }
	Biquad postLow, postHigh;
	DelayLine echo;
	OnePoleLowPass echoDamp;
	DelayLine comb[4], allpass[2];
	OnePoleLowPass combDamp[4];
	double combDelay[4] = { 0.0 }, allpassDelay[2] = { 0.0 };

	void resetFilters ()
	{
		for (auto& f : lowCut) f.reset ();
		for (auto& f : highCut) f.reset ();
		honk.reset ();
		resetDrive ();
		sag.reset ();
		hilbert.reset ();
		vocoder.reset ();
		for (auto& f : aaPre) f.reset ();
		for (auto& f : aaPost) f.reset ();
		held = 0.0;
		for (auto& f : notch) f.reset ();
		std::fill (hold.begin (), hold.end (), 0.0);
		holdPos = 0;
		wobble.reset ();
		hissDark.reset ();
		hissBright.reset ();
		crackle = 0.0;
		tailBand.reset ();
		spkHigh.reset (); spkBox.reset (); spkMode[0].reset (); spkMode[1].reset ();
		spkLow.reset (); rattleHigh.reset ();
		horn.reset ();
		hornDamp.reset ();
		resetHowl ();
		ir.reset ();
		postLow.reset ();
		postHigh.reset ();
		echo.reset ();
		echoDamp.reset ();
		for (auto& d : comb) d.reset ();
		for (auto& d : allpass) d.reset ();
		for (auto& f : combDamp) f.reset ();
	}
};

//------------------------------------------------------------------------
Dsp::Dsp ()
{
	mCh.resize (kMaxChannels);
	for (int id = 0; id < static_cast<int> (kNumParams); ++id)
	{
		const ParamDef& d = kParams[id];
		mSmooth[id].snap (d.plainToInternal (d.plainDefault));
		mSpan[id] = std::max (1e-9, std::fabs (d.internalMax - d.internalMin));
		// A value no parameter can have, so the first look at every block
		// computes its coefficients. NOT NaN: under fast-math (the SDK's
		// /fp:fast on Windows) "x != NaN" may compile to false, and a block
		// switched on from Off then never designed its filters - the codec's
		// anti-alias filters stayed out and Off -> 8000 clicked +32 dB.
		mLast[id] = std::numeric_limits<double>::lowest ();
	}
	setSampleRate (44100.0);
}

Dsp::~Dsp () = default;

//------------------------------------------------------------------------
void Dsp::setSampleRate (double fs)
{
	if (! (fs > 1000.0))
		fs = 44100.0;
	mFs = fs;
	carrierSeries ();   // built here, off the audio thread, not on first use

	// A 20 ms time constant at control rate: a full-scale jump in a gain
	// moves at most ~0.6 % per sample.
	mSmoothK = 1.0 - std::exp (-(kControlBlock / fs) / 0.020);
	for (auto& s : mSmooth)
		s.setCoefficient (mSmoothK);

	mTalk.setSampleRate (fs);
	mVoiced.setSampleRate (fs);
	mBypassStep = 1.0 / (0.010 * fs);
	mBlockFadeStep = 1.0 / (0.005 * fs);
	mHowlEnv.setTimes (fs, 10.0, 120.0);
	mEchoTapStep = 1.0 / (0.030 * fs);
	mHoldLength = std::max (1, static_cast<int> (kHoldMs * 0.001 * fs));
	mBeepLength = std::max (1, static_cast<int> (kBeepMs * 0.001 * fs));

	for (int c = 0; c < kMaxChannels; ++c)
	{
		Channel& ch = mCh[static_cast<std::size_t> (c)];
		ch.vocoder.setSampleRate (fs);
		ch.hold.assign (static_cast<std::size_t> (mHoldLength), 0.0);
		ch.wobble.allocate (static_cast<int> (kMaxWobbleDelayMs * 0.001 * fs) + 8);
		ch.horn.allocate (static_cast<int> (kMaxHornMs * 0.001 * fs) + 8);
		ch.howl.allocate (static_cast<int> (kMaxHowlMs * 0.001 * fs) + 8);
		ch.ir.allocate (fs);
		ch.echo.allocate (static_cast<int> (kMaxEchoMs * 0.001 * fs) + 8);
		const double stretch = (c == 1) ? 1.037 : 1.0;
		for (int i = 0; i < 4; ++i)
		{
			ch.combDelay[i] = kCombMs[i] * stretch * 0.001 * fs;
			ch.comb[i].allocate (static_cast<int> (ch.combDelay[i]) + 8);
			ch.combDamp[i].setCutoff (fs, 4500.0);
		}
		for (int i = 0; i < 2; ++i)
		{
			ch.allpassDelay[i] = kAllpassMs[i] * stretch * 0.001 * fs;
			ch.allpass[i].allocate (static_cast<int> (ch.allpassDelay[i]) + 8);
		}
		ch.dcBlock.setHighPass1 (fs, 10.0);
		ch.hissDark.setCutoff (fs, 600.0);
		ch.hissBright.setCutoff (fs, 3000.0);
		ch.tailBand.setBandPass (fs, 2200.0, 0.6);
		ch.hornDamp.setCutoff (fs, 6000.0);
		ch.echoDamp.setCutoff (fs, 4000.0);
		ch.rattleHigh.setHighPass (fs, 1500.0, 0.7071);
		ch.sag.setTimes (fs, 5.0, 150.0);
		// 1x <-> 2x passes flat to 0.4 fs; 2x <-> 4x only has to clear
		// the images of that, so three coefficients do.
		ch.osUp1.design (4, 0.1);
		ch.osDown1.design (4, 0.1);
		ch.osUp2.design (3, 0.25);
		ch.osDown2.design (3, 0.25);
	}
	mLevelDetector.setTimes (fs, 5.0, 150.0);
	mDropEnv.setTimes (fs, 1.0, 60.0);
	reset ();
}

//------------------------------------------------------------------------
void Dsp::reset ()
{
	snapToTargets ();
	for (int c = 0; c < kMaxChannels; ++c)
	{
		Channel& ch = mCh[static_cast<std::size_t> (c)];
		ch.resetFilters ();
		ch.noise.setSeed (0xA5A5u + 977u * static_cast<std::uint32_t> (c));
	}
	mTalk.reset ();
	mVoiced.reset ();
	mIsVoiced = true;
	mLevelDetector.reset ();
	mCarrierPhase = mShiftPhase = mCodecPhase = 0.0;
	mFadeLfo.reset (0xFADEu);
	mNotchLfo.reset (0x7070u);
	mFadeValue = mNotchValue = 0.0;
	mDropRng.setSeed (0xD509u);
	mDropRemaining = 0;
	mDropGain = 1.0;
	mDropEnv.reset ();
	settleFades ();
	mCodecAaRun = false;
	mEchoTapA = mEchoTapB = mSmooth[kEchoTime].target () * 0.001 * mFs;
	mEchoTapMix = 0.0;
	mEchoTapMoving = false;
	mWobblePhase = 0.0;
	mHumPhase = mWhistlePhase = mBeepPhase = 0.0;
	mDriftLfo.reset (0xD21Fu);
	mKeyRng.setSeed (0x6E7u);
	mKeyOn = false;
	mKeyRemaining = 0;
	mKeyEnv = 0.0;
	mBeepRemaining = 0;
	mTailPending = false;
	mTailRemaining = 0;
	mBypassMix = mBypass ? 1.0 : 0.0;
	mHowlEnv.reset ();
	mHowlRunning = false;

	// Run one control step so the gains and activity flags match the
	// (snapped) parameters before the first sample.
	mForceCoeffs = true;
	controlStep ();
	mInGain0 = mInGain1;
	mTrim0 = mTrim1;
	mMix0 = mMix1;
	mWidth0 = mWidth1;
}

//------------------------------------------------------------------------
void Dsp::snapToTargets ()
{
	for (auto& s : mSmooth)
		s.snap (s.target ());
	mForceCoeffs = true;

	// The per-sample ramps jump too, or the first block after a snap
	// would still glide from the old gains.
	mInGain0 = mInGain1 = dbToGain (sm (kInputGain));
	mTrim0 = mTrim1 = dbToGain (sm (kOutputTrim));
	mMix0 = mMix1 = sm (kMix);
	mWidth0 = mWidth1 = sm (kWidth);
}

//------------------------------------------------------------------------
void Dsp::setParameter (ParamID id, double value)
{
	if (id >= kNumParams || ! std::isfinite (value))
		return;
	const ParamDef& d = kParams[id];
	value = clampd (value, std::min (d.internalMin, d.internalMax), std::max (d.internalMin, d.internalMax));
	mSmooth[id].setTarget (value);
	// Stepped parameters do not glide.
	if (d.type != ParamType::Float)
		mSmooth[id].snap (value);
}

void Dsp::setNormalized (ParamID id, double normalized)
{
	if (id >= kNumParams)
		return;
	setParameter (id, kParams[id].toInternal (normalized));
}

double Dsp::parameter (ParamID id) const
{
	return (id < kNumParams) ? mSmooth[id].target () : 0.0;
}

//------------------------------------------------------------------------
bool Dsp::changed (std::initializer_list<int> ids)
{
	bool any = mForceCoeffs;
	for (int id : ids)
	{
		if (mSmooth[id].value () != mLast[id])
		{
			mLast[id] = mSmooth[id].value ();
			any = true;
		}
	}
	return any;
}

//------------------------------------------------------------------------
// The control-rate step: smoothers, activity, gains, coefficients.
//------------------------------------------------------------------------
//------------------------------------------------------------------------
// The Off ends of the cut filters and of the codec rate. A glide TO Off
// sweeps through settings that are not a wire - a filter at 20 kHz, a
// sample-and-hold just under the host rate dropping one sample in
// thousands - and the block then cuts out; that clicked by 4 to 20 dB.
// So a block asked for Off holds its last setting and fades out over
// 5 ms; one asked for a setting from Off jumps to it and fades in.
// Between two real settings everything glides as before.
//------------------------------------------------------------------------
void Dsp::offEnds ()
{
	const bool bitsOn = stepped (kBits) < static_cast<int> (kBitsOff);
	struct End { int id; double off; BlockFade* fade; bool* want; bool canHold; };
	const End ends[] = {
		{ kLowCut,      kCutOffLow,    &mLowCutFade,   &mLowCutWant,   true },
		{ kHighCut,     kCutOffHigh,   &mHighCutFade,  &mHighCutWant,  true },
		{ kCodecRate,   kCodecRateOff, &mCodecFade,    &mCodecWant,    ! bitsOn },
		{ kPostLowCut,  kCutOffLow,    &mPostLowFade,  &mPostLowWant,  true },
		{ kPostHighCut, kCutOffHigh,   &mPostHighFade, &mPostHighWant, true },
	};
	for (const End& e : ends)
	{
		Smoother& sm = mSmooth[e.id];
		const bool wantOff = sm.target () == e.off;
		if (e.id == kCodecRate)
			*e.want = ! wantOff || bitsOn;
		else
			*e.want = ! wantOff;
		if (wantOff && sm.value () != e.off)
		{
			// Hold while it fades out (the smoother is not stepped), then
			// land on Off exactly. With Bits on, the codec stays in and
			// only its rate goes: no fade to hide behind, so it jumps.
			if (! e.canHold || e.fade->gain <= 0.0)
				sm.jump (e.off);
		}
		else if (! wantOff && sm.value () == e.off)
			sm.jump (sm.target ());
		else
			sm.step (mSpan[e.id]);
	}
}

/** After reset or a snap: every fade at its end, so nothing fades in from
    a standing start. */
void Dsp::settleFades ()
{
	const auto put = [] (BlockFade& f, bool on) { f.gain = on ? 1.0 : 0.0; };
	const bool bitsOn = stepped (kBits) < static_cast<int> (kBitsOff);
	put (mLowCutFade, mSmooth[kLowCut].target () > kCutOffLow);
	put (mHighCutFade, mSmooth[kHighCut].target () < kCutOffHigh);
	put (mCodecFade, mSmooth[kCodecRate].target () < kCodecRateOff || bitsOn);
	put (mPostLowFade, mSmooth[kPostLowCut].target () > kCutOffLow);
	put (mPostHighFade, mSmooth[kPostHighCut].target () < kCutOffHigh);
	put (mShiftFade, mSmooth[kFreqShift].target () != 0.0);
	mIr = mIrNext;
	put (mIrFade, stepped (kSpeakerType) == kSpeakerIr && usableIr (mIr));
	mIrRunning = false;   // so the convolver is cleared before it is heard
	mDriveFade = (mSmooth[kDrive].target () > 0.0 || mSmooth[kBias].target () != 0.0) ? 1.0 : 0.0;
	mDriveRunning = false;   // so its state is cleared on the first sample
}

void Dsp::controlStep ()
{
	for (int id = 0; id < static_cast<int> (kNumParams); ++id)
		if (id != kLowCut && id != kHighCut && id != kCodecRate && id != kPostLowCut && id != kPostHighCut)
			mSmooth[id].step (mSpan[id]);
	offEnds ();

	// Gains ramp per sample from the last step's value to this one's.
	mInGain0 = mInGain1;  mInGain1 = dbToGain (sm (kInputGain));
	mTrim0 = mTrim1;      mTrim1 = dbToGain (sm (kOutputTrim));
	mMix0 = mMix1;        mMix1 = sm (kMix);
	mWidth0 = mWidth1;    mWidth1 = sm (kWidth);

	// The off ends are exact: the smoothers snap and the table returns its
	// ends exactly, so these are equalities in effect.
	const bool wasVoc = mVocoderOn;
	const bool wasEcho = mEchoOn, wasRoom = mRoomOn, wasHorn = mHornOn;

	mLowCutOn = sm (kLowCut) > kCutOffLow;
	mHighCutOn = sm (kHighCut) < kCutOffHigh;
	mHonkOn = sm (kHonkGain) != 0.0;
	mLevellerOn = sm (kRatio) > 1.0;
	mDriveOn = sm (kDrive) > 0.0 || sm (kBias) != 0.0;
	mModOn = sm (kModDepth) > 0.0;
	// The shift glides to and from 0 Hz as any setting does; only once it
	// has landed on 0 does the shifter fade out (over 5 ms, running at
	// 0 Hz), and it fades in as it leaves 0. Switching it out at 0 ticked.
	mShiftWant = sm (kFreqShift) != 0.0 || mSmooth[kFreqShift].target () != 0.0;
	mShiftOn = mShiftFade.running (mShiftWant);
	mVocoderOn = sm (kVocoderAmount) > 0.0;
	mRateOn = sm (kCodecRate) < kCodecRateOff;
	mBitsOn = stepped (kBits) < static_cast<int> (kBitsOff);
	mFadeOn = sm (kFadeDepth) > 0.0;
	mNotchOn = sm (kFadeSelectivity) > 0.0;
	mDropoutsOn = sm (kDropouts) > 0.0 || mDropRemaining > 0 || mDropGain < 1.0;
	mWobbleOn = sm (kWobbleDepth) > 0.0;
	mSpeakerOn = sm (kSpeakerAmount) > 0.0;
	// A new IR waits for the old one to fade out to the model, then comes
	// in from cleared state.
	if (mIrNext != mIr && (mIrFade.gain <= 0.0 || ! mSpeakerOn))
	{
		mIr = mIrNext;
		mIrRunning = false;
	}
	mIrWant = stepped (kSpeakerType) == kSpeakerIr && usableIr (mIr) && mIr == mIrNext;
	mHornOn = mSpeakerOn && sm (kHornLength) > 0.0;
	mHowlOn = sm (kHowl) > 0.0;
	mPostLowOn = sm (kPostLowCut) > kCutOffLow;
	mPostHighOn = sm (kPostHighCut) < kCutOffHigh;
	mEchoOn = sm (kEchoLevel) > kLevelOffDb;
	mRoomOn = sm (kRoom) > 0.0;
	mNoiseOn = sm (kHissLevel) > kLevelOffDb || sm (kHumLevel) > kLevelOffDb
	           || (sm (kCrackleDensity) > 0.0 && sm (kCrackleLevel) > kLevelOffDb)
	           || sm (kWhistleLevel) > kLevelOffDb
	           || sm (kSquelchTail) > 0.0 || sm (kBeepLevel) > kLevelOffDb
	           || mBeepRemaining > 0 || mTailRemaining > 0;

	// A block switching back on starts from clean state, not from whatever
	// it was holding when it went quiet - a stale echo is a burst of the
	// past.
	for (auto& ch : mCh)
	{
		if (mVocoderOn && ! wasVoc)
			ch.vocoder.reset ();
		if (mEchoOn && ! wasEcho)
		{
			ch.echo.reset ();
			ch.echoDamp.reset ();
		}
		if (mRoomOn && ! wasRoom)
		{
			for (auto& d : ch.comb) d.reset ();
			for (auto& d : ch.allpass) d.reset ();
		}
		if (mHornOn && ! wasHorn)
			ch.horn.reset ();
	}

	const int lowSlope = stepped (kLowCutSlope), highSlope = stepped (kHighCutSlope);
	if (lowSlope != mLowSlope)
	{
		mLowSlope = lowSlope;
		for (auto& ch : mCh)
			for (auto& f : ch.lowCut) f.reset ();
		mForceCoeffs = true;
	}
	if (highSlope != mHighSlope)
	{
		mHighSlope = highSlope;
		for (auto& ch : mCh)
			for (auto& f : ch.highCut) f.reset ();
		mForceCoeffs = true;
	}

	updateCoefficients ();
	mForceCoeffs = false;
}

//------------------------------------------------------------------------
void Dsp::updateCoefficients ()
{
	const double fs = mFs;

	// Pre-filter.
	if (changed ({ kLowCut, kHighCut, kCornerResonance }))
	{
		const double res = sm (kCornerResonance);
		for (auto& ch : mCh)
		{
			designCut (ch.lowCut, false, mLowSlope, fs, sm (kLowCut), res);
			designCut (ch.highCut, true, mHighSlope, fs, sm (kHighCut), res);
		}
	}
	if (changed ({ kHonkFreq, kHonkGain, kHonkQ }))
		for (auto& ch : mCh)
			ch.honk.setPeak (fs, sm (kHonkFreq), sm (kHonkQ), sm (kHonkGain));

	// Leveller.
	if (changed ({ kAttack, kRelease, kThreshold, kRatio }))
	{
		mLevelDetector.setTimes (fs, sm (kAttack), sm (kRelease));
		// Full make-up for a -12 dBFS voice, so a heavily squashed patch
		// comes out at much the level it went in. What is below the
		// threshold rises - which is what broadcast AGC sounds like.
		const double over = kLevellerRefDb - sm (kThreshold);
		const double slope = 1.0 / sm (kRatio) - 1.0;
		mLevMakeUpDb = (over > 0.0) ? -slope * over : 0.0;
	}

	// Drive.
	if (changed ({ kDrive, kDriveTilt }))
	{
		mDriveGain = dbToGain (sm (kDrive));
		// Full make-up: a small signal passes at unity, so Drive changes
		// the character and not the level of the quiet parts.
		mDriveMakeUp = dbToGain (-sm (kDrive));
		const double t = sm (kDriveTilt);
		mTiltLow = (t < 0.0) ? dbToGain (-t * 12.0) : 1.0;
		mTiltHigh = (t > 0.0) ? dbToGain (t * 12.0) : 1.0;
		for (auto& ch : mCh)
		{
			ch.tiltPre.setCutoff (fs, 800.0);
			ch.tiltPost.setCutoff (fs, 800.0);
		}
	}

	// Codec.
	if (changed ({ kCodecRate, kAntiAlias, kBits, kCompanding }))
	{
		const double rate = sm (kCodecRate);
		const double aa = sm (kAntiAlias);
		mCodecAa = mRateOn && aa > 0.0;
		if (mRateOn || mBitsOn)
			mCodecAaRun = mCodecAa;
		if (mCodecAa)
		{
			const double lo = 0.45 * rate, hi = 0.49 * fs;
			const double fc = (lo >= hi) ? hi : lo * std::pow (hi / lo, 1.0 - aa);
			for (auto& ch : mCh)
			{
				ch.aaPre[0].setLowPass (fs, fc, 0.5412);
				ch.aaPre[1].setLowPass (fs, fc, 1.3066);
				ch.aaPost[0].setLowPass (fs, fc, 0.5412);
				ch.aaPost[1].setLowPass (fs, fc, 1.3066);
			}
		}
		mQuantLevels = std::pow (2.0, stepped (kBits) - 1);
		const double c = sm (kCompanding);
		mMu = (c > 0.0) ? std::pow (256.0, c) - 1.0 : 0.0;   // 255 at full: G.711's mu
	}
	if (mVocoderOn)
		for (auto& ch : mCh)
			ch.vocoder.setSettings (stepped (kVocoderMode), sm (kVocoderFrame),
			                        stepped (kVocoderOrder), sm (kRobotPitch));

	// Transmission: the notches follow their LFO, so they move every step.
	if (mNotchOn)
	{
		const double sel = sm (kFadeSelectivity);
		const double f1 = 300.0 * std::pow (2.0, 4.0 * mNotchValue);
		const double depth = 0.4 + 0.6 * mFadeValue;
		for (auto& ch : mCh)
		{
			ch.notch[0].setPeak (fs, f1, 2.5, -30.0 * sel * depth);
			ch.notch[1].setPeak (fs, f1 * 1.7, 2.5, -20.0 * sel * depth);
		}
	}

	// Noise.
	if (changed ({ kHissLevel, kHumLevel, kCrackleLevel, kWhistleLevel, kTailLevel, kBeepLevel }))
	{
		const auto lvl = [] (double db) { return db > kLevelOffDb ? dbToGain (db) : 0.0; };
		mHissGain = lvl (sm (kHissLevel));
		mHumGain = lvl (sm (kHumLevel));
		mCrackleGain = lvl (sm (kCrackleLevel));
		mWhistleGain = lvl (sm (kWhistleLevel));
		mTailGain = dbToGain (sm (kTailLevel));
		mBeepGain = lvl (sm (kBeepLevel));
	}

	// Speaker.
	if (mSpeakerOn && changed ({ kSpeakerSize, kSpeakerBox, kSpeakerModes, kHornLength, kHornFeedback }))
	{
		for (auto& ch : mCh)
			designSpeaker (ch.spkHigh, ch.spkBox, ch.spkMode, ch.spkLow, fs, sm (kSpeakerSize),
			               sm (kSpeakerBox), sm (kSpeakerModes));
		mHornDelay = 2.0 * sm (kHornLength) * 0.01 / 343.0 * fs;
		const double fbk = sm (kHornFeedback);
		mHornNorm = std::sqrt (1.0 - fbk * fbk);
	}

	// Feedback howl.
	if (mHowlOn && changed ({ kHowlPitch }))
	{
		const double f = sm (kHowlPitch);
		for (auto& ch : mCh)
			ch.howlBand.setBandPass (fs, f, kHowlQ);
		const double periods = std::max (1.0, std::floor (kHowlLoopMs * 0.001 * f + 0.5));
		mHowlDelay = periods * fs / f;
	}

	if (mHowlOn)
		updateHowlNorm ();

	// Post-filter.
	if (changed ({ kPostLowCut, kPostHighCut }))
		for (auto& ch : mCh)
		{
			ch.postLow.setHighPass (fs, sm (kPostLowCut), 0.70710678);
			ch.postHigh.setLowPass (fs, sm (kPostHighCut), 0.70710678);
		}

	// Space.
	if (changed ({ kEchoTime, kEchoLevel }))
	{
		mEchoDelay = mSmooth[kEchoTime].target () * 0.001 * fs;
		mEchoGain = (sm (kEchoLevel) > kLevelOffDb) ? dbToGain (sm (kEchoLevel)) : 0.0;
	}
}

//------------------------------------------------------------------------
// The five curves. Each passes through zero with unit slope, so a little
// drive is a little colour and nothing jumps.
//------------------------------------------------------------------------
double Dsp::shape (int curve, double x) const
{
	switch (curve)
	{
		case kCurveTube:
			// Asymmetric: the negative side saturates sooner, which is
			// where the even harmonics of a single-ended valve come from.
			return (x >= 0.0) ? 1.0 - std::exp (-x) : (std::exp (1.5 * x) - 1.0) / 1.5;
		case kCurveHard:
			return clampd (x, -1.0, 1.0);
		case kCurveFold:
		{
			// Triangle fold: identity on [-1, 1], reflected beyond.
			double t = (x + 1.0) * 0.25;
			t -= std::floor (t);
			return 1.0 - 4.0 * std::fabs (t - 0.5);
		}
		case kCurveRectify:
			return std::tanh (std::fabs (x));
		default:
			return std::tanh (x);
	}
}

//------------------------------------------------------------------------
// Engine: the preset crossfade.
//------------------------------------------------------------------------
void Engine::setSampleRate (double fs)
{
	mFs = fs;
	for (auto& d : mDsp)
		d.setSampleRate (fs);
	const std::size_t hist = static_cast<std::size_t> (std::max (1.0, 0.050 * fs));
	for (int c = 0; c < 2; ++c)
	{
		mHistory[c].assign (hist, 0.0f);
		mWarm[c].assign (hist, 0.0f);
		mScratch[c].assign (kChunk, 0.0f);
		mOld[c].assign (kChunk, 0.0f);
	}
	setCrossfadeMs (mFadeMs);
	reset ();
}

void Engine::setCrossfadeMs (double ms)
{
	mFadeMs = std::max (0.0, ms);
	mFadeLength = std::max (1, static_cast<int> (mFadeMs * 0.001 * mFs + 0.5));
}

void Engine::reset ()
{
	mDsp[mLive].reset ();
	mFadeLeft = 0;
	mHasPending = false;
	mHasRun = false;
	for (auto& h : mHistory)
		std::fill (h.begin (), h.end (), 0.0f);
	mHistoryPos = 0;
	mHistoryFull = false;
}

void Engine::setNormalized (ParamID id, double normalized)
{
	mDsp[mLive].setNormalized (id, normalized);
	if (mHasPending && id < kNumParams)
		mPending[id] = normalized;
}

void Engine::setBypass (bool bypass)
{
	mBypass = bypass;
	for (auto& d : mDsp)
		d.setBypass (bypass);
}

void Engine::changePreset (const double* normalized)
{
	if (! mHasRun || mFadeMs <= 0.0)
	{
		// Nothing playing yet, or the negative control: straight in.
		for (ParamID id = 0; id < kNumParams; ++id)
			mDsp[mLive].setNormalized (id, normalized[id]);
		if (! mHasRun)
			mDsp[mLive].snapToTargets ();
		return;
	}
	if (mFadeLeft > 0)
	{
		std::copy (normalized, normalized + kNumParams, mPending);
		mHasPending = true;
		return;
	}
	start (normalized);
}

void Engine::start (const double* normalized)
{
	const int next = 1 - mLive;
	Dsp& d = mDsp[next];
	for (ParamID id = 0; id < kNumParams; ++id)
		d.setNormalized (id, normalized[id]);
	d.setBypass (mBypass);
	d.reset ();   // snaps to the targets and clears every state

	// Warm it on the recent input, oldest first, so its filters, leveller,
	// talk gate and envelopes are where they would have been.
	const int len = static_cast<int> (mHistory[0].size ());
	const int count = mHistoryFull ? len : mHistoryPos;
	const int first = mHistoryFull ? mHistoryPos : 0;
	for (int c = 0; c < 2; ++c)
		for (int i = 0; i < count; ++i)
			mWarm[c][static_cast<std::size_t> (i)] = mHistory[c][static_cast<std::size_t> ((first + i) % len)];
	for (int pos = 0; pos < count; pos += kChunk)
	{
		const int n = std::min (kChunk, count - pos);
		const float* ip[2] = { mWarm[0].data () + pos, mWarm[1].data () + pos };
		float* op[2] = { mScratch[0].data (), mScratch[1].data () };
		d.process (ip, 2, op, 2, n);
	}

	mLive = next;
	mFadeLeft = mFadeLength;
}

void Engine::process (const float* const* in, int inChannels,
                      float* const* out, int outChannels, int frames)
{
	if (frames <= 0)
		return;
	mHasRun = true;
	if (mFadeLeft <= 0)
	{
		processChunk (in, inChannels, out, outChannels, frames);
		return;
	}
	for (int pos = 0; pos < frames; pos += kChunk)
	{
		const int n = std::min (kChunk, frames - pos);
		const float* ip[2] = { nullptr, nullptr };
		for (int c = 0; c < std::min (inChannels, 2); ++c)
			ip[c] = (in != nullptr && in[c] != nullptr) ? in[c] + pos : nullptr;
		float* op[2] = { nullptr, nullptr };
		for (int c = 0; c < std::min (outChannels, 2); ++c)
			op[c] = (out[c] != nullptr) ? out[c] + pos : nullptr;
		processChunk (in != nullptr ? ip : nullptr, inChannels, op, outChannels, n);
	}
}

void Engine::processChunk (const float* const* in, int inChannels,
                           float* const* out, int outChannels, int frames)
{
	// Keep the history (what both patches hear).
	const int len = static_cast<int> (mHistory[0].size ());
	for (int i = 0; i < frames; ++i)
	{
		for (int c = 0; c < 2; ++c)
		{
			const int src = (inChannels == 1) ? 0 : c;
			float v = 0.0f;
			if (in != nullptr && src < inChannels && in[src] != nullptr)
				v = std::isfinite (in[src][i]) ? in[src][i] : 0.0f;
			mHistory[c][static_cast<std::size_t> (mHistoryPos)] = v;
		}
		if (++mHistoryPos >= len)
		{
			mHistoryPos = 0;
			mHistoryFull = true;
		}
	}

	if (mFadeLeft <= 0)
	{
		mDsp[mLive].process (in, inChannels, out, outChannels, frames);
		return;
	}

	// Mid-crossfade (frames <= kChunk here). The old patch renders into
	// scratch, the new one in place, then they are mixed.
	Dsp& old = mDsp[1 - mLive];
	float* op[2] = { mOld[0].data (), mOld[1].data () };
	old.process (in, inChannels, op, 2, frames);
	mDsp[mLive].process (in, inChannels, out, outChannels, frames);
	for (int i = 0; i < frames; ++i)
	{
		const double t = 1.0 - static_cast<double> (std::max (0, mFadeLeft - i)) / mFadeLength;
		if (t >= 1.0)
			break;   // the rest of the chunk is the new patch alone, exactly
		const double g = 0.5 - 0.5 * std::cos (kPi * t);   // raised cosine; the two gains sum to 1
		for (int c = 0; c < std::min (outChannels, 2); ++c)
			if (out[c] != nullptr)
			{
				const double o = mOld[static_cast<std::size_t> (c)][static_cast<std::size_t> (i)];
				out[c][i] = static_cast<float> (o + g * (double (out[c][i]) - o));
			}
	}
	mFadeLeft = std::max (0, mFadeLeft - frames);
	if (mFadeLeft <= 0 && mHasPending)
	{
		mHasPending = false;
		start (mPending);
	}
}

//------------------------------------------------------------------------
// The five curves' antiderivatives, for ADAA: (F(x) - F(x1)) / (x - x1) is
// the curve averaged over the step, which is what removes the aliasing.
// Any constant will do; each is continuous where its curve has a corner.
//------------------------------------------------------------------------
double Dsp::shapeIntegral (int curve, double x)
{
	const auto logCosh = [] (double v) {
		const double a = std::fabs (v);
		return a + std::log1p (std::exp (-2.0 * a)) - 0.69314718055994531;
	};
	switch (curve)
	{
		case kCurveTube:
			return (x >= 0.0) ? x + std::exp (-x) - 1.0
			                  : (std::exp (1.5 * x) / 1.5 - x) / 1.5 - 1.0 / 2.25;
		case kCurveHard:
			return (std::fabs (x) <= 1.0) ? 0.5 * x * x : std::fabs (x) - 0.5;
		case kCurveFold:
		{
			// The triangle has zero mean, so its integral is periodic too.
			double t = (x + 1.0) * 0.25;
			t -= std::floor (t);
			return 4.0 * ((t < 0.5) ? 2.0 * t * t - t : 3.0 * t - 2.0 * t * t - 1.0);
		}
		case kCurveRectify:
			return (x >= 0.0) ? logCosh (x) : -logCosh (x);
		default:
			return logCosh (x);
	}
}

//------------------------------------------------------------------------
// The noise layer: one sample of everything generated, for each channel.
//------------------------------------------------------------------------
void Dsp::noiseSample (double& addL, double& addR)
{
	const double fs = mFs;

	// Noise follow: positive rides with the voice, negative fills the gaps.
	const double follow = sm (kNoiseFollow);
	const double v = mTalk.presence ();
	const double followGain = (follow >= 0.0) ? (1.0 - follow) + follow * v
	                                          : (1.0 + follow) + (-follow) * (1.0 - v);

	double shared = 0.0;

	// Hum, with buzz: a squared-up fundamental and a full-wave rectified
	// one for the even harmonics a rectifier puts on the supply.
	if (mHumGain > 0.0)
	{
		const double mains = (stepped (kHumMains) == kMains60) ? 60.0 : 50.0;
		mHumPhase += kTwoPi * mains / fs;
		if (mHumPhase >= kTwoPi)
			mHumPhase -= kTwoPi;
		const double s = std::sin (mHumPhase);
		const double buzz = 0.5 * std::tanh (6.0 * s) / std::tanh (6.0)
		                    + 0.75 * (2.0 * std::fabs (s) - 4.0 / kPi);
		const double b = sm (kHumBuzz);
		shared += mHumGain * ((1.0 - b) * s + b * buzz);
	}

	// Whistle: a heterodyne that wanders, optionally keyed like morse.
	if (mWhistleGain > 0.0)
	{
		const double drift = sm (kWhistleDrift);
		const double wander = (drift > 0.0) ? (2.0 * mDriftLfo.process (fs, 0.3) - 1.0) : 0.0;
		const double f = sm (kWhistleFreq) * (1.0 + 0.03 * drift * wander);
		mWhistlePhase += kTwoPi * f / fs;
		if (mWhistlePhase >= kTwoPi)
			mWhistlePhase -= kTwoPi;

		double key = 1.0;
		const double keying = sm (kWhistleKeying);
		if (keying > 0.0)
		{
			if (--mKeyRemaining <= 0)
			{
				const int dit = static_cast<int> (kDitMs * 0.001 * fs);
				mKeyOn = ! mKeyOn;
				if (mKeyOn)
					mKeyRemaining = dit * ((mKeyRng.uniform () < 0.6) ? 1 : 3);
				else
				{
					const double u = mKeyRng.uniform ();
					mKeyRemaining = dit * (u < 0.6 ? 1 : (u < 0.9 ? 3 : 7));
				}
			}
			const double target = mKeyOn ? 1.0 : 0.0;
			mKeyEnv += (target - mKeyEnv) * (1.0 - std::exp (-1.0 / (0.004 * fs)));
			key = (1.0 - keying) + keying * mKeyEnv;
		}
		shared += mWhistleGain * key * std::sin (mWhistlePhase);
	}

	shared *= followGain;

	// The roger beep / Quindar tone, unaffected by noise follow.
	double beep = 0.0;
	if (mBeepRemaining > 0)
	{
		const int done = mBeepLength - mBeepRemaining;
		const int ramp = std::max (1, static_cast<int> (0.005 * fs));
		double env = 1.0;
		if (done < ramp)
			env = 0.5 - 0.5 * std::cos (kPi * done / ramp);
		else if (mBeepRemaining < ramp)
			env = 0.5 - 0.5 * std::cos (kPi * mBeepRemaining / ramp);
		mBeepPhase += kTwoPi * mBeepFreq / fs;
		if (mBeepPhase >= kTwoPi)
			mBeepPhase -= kTwoPi;
		beep = mBeepGain * env * std::sin (mBeepPhase);
		if (--mBeepRemaining == 0 && mTailPending)
		{
			mTailPending = false;
			mTailRemaining = mTailLength;
		}
	}

	double tailEnv = 0.0;
	if (mTailRemaining > 0)
	{
		// Flat for three quarters, then a fade: the carrier dropping.
		const double left = static_cast<double> (mTailRemaining) / mTailLength;
		tailEnv = (left > 0.25) ? 1.0 : left * 4.0;
		--mTailRemaining;
	}

	const double hiss = mHissGain;
	const double colour = sm (kHissColour);
	const double crackleP = sm (kCrackleDensity) / fs;
	const double crackleDecay = std::exp (-1.0 / (0.00025 * fs));

	double* add[2] = { &addL, &addR };
	for (int c = 0; c < kMaxChannels; ++c)
	{
		Channel& ch = mCh[static_cast<std::size_t> (c)];
		double n = 0.0;

		if (hiss > 0.0)
		{
			const double w = ch.noise.bipolar () * 1.7320508;   // unit RMS
			const double dark = ch.hissDark.process (w) * 2.5;
			const double bright = (w - ch.hissBright.process (w)) * 1.4;
			const double coloured = (colour < 0.0) ? w + (-colour) * (dark - w)
			                                       : w + colour * (bright - w);
			n += hiss * coloured;
		}

		if (mCrackleGain > 0.0 && crackleP > 0.0)
		{
			if (ch.noise.uniform () < crackleP)
			{
				const double u = ch.noise.uniform ();
				const double amp = mCrackleGain * (0.3 + 1.7 * u * u);
				ch.crackle += (ch.noise.uniform () < 0.5) ? amp : -amp;
			}
			n += ch.crackle;
			ch.crackle = clean (ch.crackle * crackleDecay);
		}

		n *= followGain;

		if (tailEnv > 0.0)
			n += mTailGain * tailEnv * 2.0 * ch.tailBand.process (ch.noise.bipolar () * 1.7320508);

		*add[c] = n + shared + beep;
	}
}

//------------------------------------------------------------------------
void Dsp::process (const float* const* in, int inChannels,
                   float* const* out, int outChannels, int frames)
{
	if (frames <= 0 || out == nullptr || outChannels <= 0)
		return;

	const int nOut = std::min (outChannels, kMaxChannels);
	const int nIn = (in == nullptr) ? 0 : std::min (inChannels, kMaxChannels);
	const double fs = mFs;

	int pos = 0;
	while (pos < frames)
	{
		const int n = std::min (kControlBlock, frames - pos);
		controlStep ();

		const double inStep = (mInGain1 - mInGain0) / n;
		const double trimStep = (mTrim1 - mTrim0) / n;
		const double mixStep = (mMix1 - mMix0) / n;
		const double widthStep = (mWidth1 - mWidth0) / n;
		const bool widthOn = ! (mWidth0 == 1.0 && mWidth1 == 1.0);
		const bool mixOn = ! (mMix0 == 1.0 && mMix1 == 1.0);

		const int curve = stepped (kCurve);
		const double bias = 0.5 * sm (kBias);
		const double sagAmt = sm (kDriveSag);
		const bool tiltOn = sm (kDriveTilt) != 0.0;
		const double depth = sm (kModDepth), amRing = sm (kAmRing), cshape = sm (kCarrierShape);
		const double carrierFreq = sm (kCarrierFreq);
		const double carrierInc = kTwoPi * carrierFreq / fs;
		const double shiftInc = kTwoPi * sm (kFreqShift) / fs;
		const double vocAmt = sm (kVocoderAmount);
		const double rateInc = sm (kCodecRate) / fs;
		const double fadeDepth = sm (kFadeDepth), fadeRate = sm (kFadeRate);
		const double dropP = sm (kDropouts) / fs;
		const int dropLen = std::max (1, static_cast<int> (sm (kDropoutLength) * 0.001 * fs));
		const int fill = stepped (kDropoutFill);
		const double dropRamp = 1.0 / (0.002 * fs);
		const double driveFadeStep = 1.0 / (0.005 * fs);
		const double wobbleRate = sm (kWobbleRate);
		const double wobbleAmp = sm (kWobbleDepth) / (kTwoPi * wobbleRate) * fs;   // samples
		const double spkAmt = sm (kSpeakerAmount), rattle = sm (kRattle);
		const double howlRoot = std::sqrt (sm (kHowl));
		const bool modesOn = sm (kSpeakerModes) > 0.0;
		const double hornFb = sm (kHornFeedback);
		const double echoFb = sm (kEchoFeedback);
		const double room = sm (kRoom);
		const double ratio = sm (kRatio), threshold = sm (kThreshold);
		const double invMu = (mMu > 0.0) ? 1.0 / std::log1p (mMu) : 0.0;

		// Noise fill sits 6 dB under the RMS of the signal it replaces
		// (0.35 x a sine's peak envelope), so a dropout on silence is silent
		// and one in loud speech does not burst far above it. A fixed
		// -20 dBFS fill stood ~35 dB over the hiss on an idle channel.
		const auto noiseLevel = [&] () { return 0.35 * mDropEnv.value () * mDropRng.bipolar () * 1.7320508; };

		for (int i = 0; i < n; ++i)
		{
			const int f = pos + i;

			// Input, sanitised: a non-finite input becomes silence rather
			// than poisoning every recursive filter downstream.
			double dry[2] = { 0.0, 0.0 };
			for (int c = 0; c < nIn; ++c)
				if (in[c] != nullptr)
					dry[c] = finiteOr0 (in[c][f]);
			if (nIn == 1)
				dry[1] = dry[0];

			const double mono = 0.5 * (dry[0] + dry[1]);
			const int edge = mTalk.process (mono);
			if (mVocoderOn)
				mIsVoiced = mVoiced.process (mono);

			// Talk edges start the beep and the squelch tail.
			if (edge != 0 && mNoiseOn)
			{
				const bool beepOn = mBeepGain > 0.0;
				const bool both = stepped (kBeepWhen) == kBeepStartAndEnd;
				if (edge > 0)
				{
					mTailRemaining = 0;
					mTailPending = false;
					if (beepOn && both)
					{
						mBeepFreq = sm (kBeepPitch);
						mBeepRemaining = mBeepLength;
					}
				}
				else
				{
					mTailLength = std::max (1, static_cast<int> (sm (kSquelchTail) * 0.001 * fs));
					const bool tail = sm (kSquelchTail) > 0.0;
					if (beepOn)
					{
						// Quindar's end tone sat 50 Hz below its start tone.
						mBeepFreq = sm (kBeepPitch) * (both ? 2475.0 / 2525.0 : 1.0);
						mBeepRemaining = mBeepLength;
						mTailPending = tail;
					}
					else if (tail)
						mTailRemaining = mTailLength;
				}
			}

			const double inGain = mInGain0 + inStep * (i + 1);
			double x[2] = { dry[0] * inGain, dry[1] * inGain };

			// Pre-filter.
			const bool lowRun = mLowCutOn && mLowCutFade.running (mLowCutWant);
			const bool highRun = mHighCutOn && mHighCutFade.running (mHighCutWant);
			if (lowRun || highRun || mHonkOn)
			{
				const int nl = sectionsFor (mLowSlope), nh = sectionsFor (mHighSlope);
				const bool lowStart = mLowCutFade.starting (mLowCutWant), highStart = mHighCutFade.starting (mHighCutWant);
				if (lowRun)
					mLowCutFade.advance (mLowCutWant, mBlockFadeStep);
				if (highRun)
					mHighCutFade.advance (mHighCutWant, mBlockFadeStep);
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					if (lowRun)
					{
						if (lowStart)
							for (auto& f : ch.lowCut) f.reset ();
						double y = x[c];
						for (int s = 0; s < nl; ++s)
							y = ch.lowCut[s].process (y);
						x[c] = mLowCutFade.mix (x[c], y);
					}
					if (highRun)
					{
						if (highStart)
							for (auto& f : ch.highCut) f.reset ();
						double y = x[c];
						for (int s = 0; s < nh; ++s)
							y = ch.highCut[s].process (y);
						x[c] = mHighCutFade.mix (x[c], y);
					}
					if (mHonkOn)
						x[c] = ch.honk.process (x[c]);
				}
			}

			// Leveller: linked, feed-forward, 6 dB soft knee.
			if (mLevellerOn)
			{
				const double e = mLevelDetector.process (std::max (std::fabs (x[0]), std::fabs (x[1])));
				const double levelDb = 20.0 * std::log10 (e + 1e-12);
				const double over = levelDb - threshold;
				const double slope = 1.0 / ratio - 1.0;
				constexpr double knee = 6.0;
				double gr;
				if (2.0 * over < -knee)
					gr = 0.0;
				else if (2.0 * std::fabs (over) <= knee)
					gr = slope * (over + knee * 0.5) * (over + knee * 0.5) / (2.0 * knee);
				else
					gr = slope * over;
				const double g = dbToGain (gr + mLevMakeUpDb);
				x[0] *= g;
				x[1] *= g;
			}

			// Drive. The curve runs at four times the rate, with first-order
			// antiderivative anti-aliasing on top: a hard curve's harmonics
			// run far past Nyquist, and at 1x they fold back as junk that is
			// no harmonic of the voice (THE_LAB, 2026-11-28: a spur 6.7 dB
			// under a 10 kHz tone). The half-bands cost about 2.7 samples
			// of group delay, so the block fades in and out over 5 ms.
			if (mDriveOn || mDriveFade > 0.0)
			{
				if (! mDriveRunning)
				{
					for (auto& ch : mCh)
						ch.resetDrive ();
					mDriveRunning = true;
				}
				mDriveFade = mDriveOn ? std::min (1.0, mDriveFade + driveFadeStep)
				                      : std::max (0.0, mDriveFade - driveFadeStep);
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					const double input = x[c];
					double s = x[c];
					if (tiltOn)
					{
						const double lp = ch.tiltPre.process (s);
						s = lp * mTiltLow + (s - lp) * mTiltHigh;
					}
					// Sag: loud syllables push the gain and the bias, and
					// the supply pulls the level down behind them.
					const double sag = (sagAmt > 0.0) ? sagAmt * std::min (1.0, ch.sag.process (input)) : 0.0;
					const double g = mDriveGain * (1.0 + 2.0 * sag);
					const double b = bias + 0.3 * sag;
					// ADAA remembers the last argument, g x + b. When the gain
					// or bias moves, re-express it at the new ones, or the
					// average spans two gains and the make-up (applied at
					// 4x too, so the down-sampler never mixes levels)
					// leaves a step behind every control change.
					if (g != ch.adaaG || b != ch.adaaB || curve != ch.adaaCurve)
					{
						if (ch.adaaG != 0.0)
							ch.adaaPrev = (ch.adaaPrev - ch.adaaB) * (g / ch.adaaG) + b;
						ch.adaaG = g;
						ch.adaaB = b;
						ch.adaaCurve = curve;
						ch.adaaPrevF = shapeIntegral (curve, ch.adaaPrev);
					}
					const double offset = shape (curve, b);
					const double makeUp = mDriveMakeUp / (1.0 + 1.5 * sag);
					double h0 = 0.0, h1 = 0.0, u[4];
					ch.osUp1.up (s, h0, h1);
					ch.osUp2.up (h0, u[0], u[1]);
					ch.osUp2.up (h1, u[2], u[3]);
					for (double& v : u)
					{
						const double arg = g * v + b;
						const double F = shapeIntegral (curve, arg);
						const double d = arg - ch.adaaPrev;
						const double curved = (std::fabs (d) < 1e-6) ? shape (curve, 0.5 * (arg + ch.adaaPrev))
						                                             : (F - ch.adaaPrevF) / d;
						ch.adaaPrev = arg;
						ch.adaaPrevF = F;
						v = (curved - offset) * makeUp;
					}
					const double d0 = ch.osDown2.down (u[0], u[1]);
					const double d1 = ch.osDown2.down (u[2], u[3]);
					double y = ch.osDown1.down (d0, d1);
					if (tiltOn)
					{
						const double lp = ch.tiltPost.process (y);
						y = lp / mTiltLow + (y - lp) / mTiltHigh;
					}
					y = ch.dcBlock.process (y);
					x[c] = (mDriveFade >= 1.0) ? y : input + mDriveFade * (y - input);
				}
				if (mDriveFade <= 0.0)
					mDriveRunning = false;
			}

			// Modulator.
			if (mModOn || mShiftOn)
			{
				if (mModOn)
				{
					mCarrierPhase += carrierInc;
					if (mCarrierPhase >= kTwoPi)
						mCarrierPhase -= kTwoPi;
					const double sine = std::sin (mCarrierPhase);
					const double square = (cshape > 0.0) ? squareCarrier (mCarrierPhase, carrierFreq, fs) : sine;
					const double car = sine + cshape * (square - sine);
					const double am = 1.0 - depth * 0.5 * (1.0 - car);
					const double ring = (1.0 - depth) + depth * car;
					const double g = am + amRing * (ring - am);
					x[0] *= g;
					x[1] *= g;
				}
				if (mShiftOn)
				{
					if (mShiftFade.starting (mShiftWant))
					{
						for (auto& ch : mCh)
							ch.hilbert.reset ();
						mShiftPhase = 0.0;
					}
					mShiftFade.advance (mShiftWant, mBlockFadeStep);
					mShiftPhase += shiftInc;
					if (mShiftPhase >= kTwoPi)
						mShiftPhase -= kTwoPi;
					else if (mShiftPhase < 0.0)
						mShiftPhase += kTwoPi;
					const double cs = std::cos (mShiftPhase), sn = std::sin (mShiftPhase);
					for (int c = 0; c < 2; ++c)
					{
						double re, im;
						mCh[static_cast<std::size_t> (c)].hilbert.process (x[c], re, im);
						x[c] = mShiftFade.mix (x[c], re * cs - im * sn);
					}
				}
			}

			// Codec.
			const bool codecOn = mCodecWant;
			const bool codecRun = (mRateOn || mBitsOn) && mCodecFade.running (codecOn);
			if (mVocoderOn || codecRun)
			{
				const bool codecStart = mCodecFade.starting (codecOn);
				if (codecRun)
					mCodecFade.advance (codecOn, mBlockFadeStep);
				bool take = true;
				if (mRateOn)
				{
					mCodecPhase += rateInc;
					take = mCodecPhase >= 1.0;
					if (take)
						mCodecPhase -= 1.0;
				}
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					double s = x[c];
					if (mVocoderOn)
					{
						const double w = ch.vocoder.process (s, mIsVoiced);
						s += vocAmt * (w - s);
					}
					if (codecRun)
					{
						if (codecStart)
						{
							for (auto& f : ch.aaPre) f.reset ();
							for (auto& f : ch.aaPost) f.reset ();
							ch.held = 0.0;
						}
						const double codecDry = s;
						if (mCodecAaRun)
							s = ch.aaPre[1].process (ch.aaPre[0].process (s));
						if (take)
						{
							double q = s;
							if (mBitsOn)
							{
								q = clampd (q, -1.0, 1.0);
								if (mMu > 0.0)
								{
									const double sg = (q < 0.0) ? -1.0 : 1.0;
									q = sg * std::log1p (mMu * std::fabs (q)) * invMu;
								}
								q = std::floor (q * mQuantLevels + 0.5) / mQuantLevels;
								q = clampd (q, -1.0, 1.0);
								if (mMu > 0.0)
								{
									const double sg = (q < 0.0) ? -1.0 : 1.0;
									q = sg * std::expm1 (std::fabs (q) / invMu) / mMu;
								}
							}
							ch.held = q;
						}
						s = ch.held;
						if (mCodecAaRun)
							s = ch.aaPost[1].process (ch.aaPost[0].process (s));
						s = mCodecFade.mix (codecDry, s);
					}
					x[c] = s;
				}
			}

			// Transmission.
			if (mFadeOn || mNotchOn)
			{
				mFadeValue = mFadeLfo.process (fs, fadeRate);
				if (mNotchOn)
					mNotchValue = mNotchLfo.process (fs, fadeRate);
				const double g = 1.0 - fadeDepth * mFadeValue;
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					double s = x[c];
					if (mNotchOn)
						s = ch.notch[1].process (ch.notch[0].process (s));
					x[c] = s * g;
				}
			}
			if (mDropoutsOn)
			{
				// Tracked only while the signal is through, so the fill
				// keeps the level of what was lost for the whole dropout.
				if (mDropGain >= 1.0 && mDropRemaining <= 0)
					mDropEnv.process (std::max (std::fabs (x[0]), std::fabs (x[1])));
				if (mDropRemaining <= 0 && dropP > 0.0 && mDropRng.uniform () < dropP)
					mDropRemaining = dropLen;
				const double target = (mDropRemaining > 0) ? 0.0 : 1.0;
				if (mDropRemaining > 0)
					--mDropRemaining;
				if (mDropGain < target)
					mDropGain = std::min (target, mDropGain + dropRamp);
				else if (mDropGain > target)
					mDropGain = std::max (target, mDropGain - dropRamp);

				const double fillNoise = (fill == kFillNoise) ? noiseLevel () : 0.0;
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					double filler = 0.0;
					const std::size_t hp = static_cast<std::size_t> (ch.holdPos);
					if (fill == kFillHold)
					{
						if (mDropGain >= 1.0)
							ch.hold[hp] = x[c];
						filler = ch.hold[hp];
						ch.holdPos = (ch.holdPos + 1) % mHoldLength;
					}
					else if (fill == kFillNoise)
						filler = fillNoise;
					if (mDropGain < 1.0)
						x[c] = x[c] * mDropGain + filler * (1.0 - mDropGain);
				}
			}
			if (mWobbleOn)
			{
				mWobblePhase += kTwoPi * wobbleRate / fs;
				if (mWobblePhase >= kTwoPi)
					mWobblePhase -= kTwoPi;
				// d(t) = A (1 - cos wt): never negative, and zero at rest,
				// so switching the wobble off at depth 0 is seamless.
				const double d = wobbleAmp * (1.0 - std::cos (mWobblePhase));
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					ch.wobble.push (x[c]);
					x[c] = ch.wobble.read (d);
				}
			}
			else
			{
				// Kept current, so turning the wobble on reads the recent
				// past rather than a stale one.
				for (int c = 0; c < 2; ++c)
					mCh[static_cast<std::size_t> (c)].wobble.push (x[c]);
			}

			// Noise & squelch joins here, before the speaker.
			if (mNoiseOn)
			{
				double nl = 0.0, nr = 0.0;
				noiseSample (nl, nr);
				x[0] += nl;
				x[1] += nr;
			}

			// Feedback howl: the SPEAKER'S OUTPUT (pushed below, after the
			// speaker) comes round again to its input, late, through the
			// band at the pitch, at a gain the voice pushes up, and limited
			// inside the loop. The speaker - model or IR - is in the loop,
			// so its own peaks help pick the note, as a real horn's do.
			if (mHowlOn)
			{
				if (! mHowlRunning)
				{
					for (auto& ch : mCh)
						ch.resetHowl ();
					mHowlEnv.reset ();
					mHowlRunning = true;
				}
				const double voice = mHowlEnv.process (std::max (std::fabs (x[0]), std::fabs (x[1])));
				const double push = std::min (1.0, voice / kHowlVoiceRef);
				const double g = howlRoot * (kHowlQuiet + kHowlPush * push) * mHowlNorm;
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					// read (d) is d samples before the last push: d - 1
					// before this sample is the loop's D samples ago.
					const double back = ch.howlBand.process (ch.howl.read (mHowlDelay - 1.0));
					// The ceiling comes down by the speaker's gain at its
					// peak, so the howl leaves the speaker under -6 dBFS too.
					const double ceiling = kHowlCeiling * std::min (1.0, mHowlNorm);
					const double ring = ceiling * std::tanh (g * back / ceiling);
					x[c] += ring;
				}
			}
			else
				mHowlRunning = false;
			if (! mSpeakerOn)
				mIrRunning = false;

			// Speaker. The howl's return is tapped after the cone (model or
			// IR) and before the rattle and the horn: the horn's own
			// resonances, fed back again, sustained a howl after the voice
			// had gone, or smothered it.
			double howlTap[2] = { x[0], x[1] };
			if (mSpeakerOn)
			{
				// The IR stands in for the modelled cone and box, with a
				// 5 ms fade either way; the model keeps running under it.
				const bool irRun = mIrFade.running (mIrWant) && usableIr (mIr);
				if (irRun)
				{
					if (! mIrRunning)
					{
						for (auto& ch : mCh)
							ch.ir.reset ();
						mIrRunning = true;
					}
					mIrFade.advance (mIrWant, mBlockFadeStep);
				}
				else
				{
					mIrRunning = false;
					mIrFade.gain = 0.0;
				}
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					double s = ch.spkHigh.process (x[c]);
					s = ch.spkBox.process (s);
					if (modesOn)
						s = ch.spkMode[1].process (ch.spkMode[0].process (s));
					s = ch.spkLow.process (s);
					if (irRun)
						s = mIrFade.mix (s, ch.ir.process (*mIr, c, x[c]));
					howlTap[c] = x[c] + spkAmt * (s - x[c]);
					if (rattle > 0.0)
					{
						// Cone break-up: noise riding on whatever exceeds a
						// fifth of full scale, high-passed into a fizz.
						const double e = std::max (0.0, std::fabs (s) - 0.2);
						s += rattle * ch.rattleHigh.process (e * ch.noise.bipolar () * 3.0);
					}
					if (mHornOn)
					{
						const double back = ch.hornDamp.process (ch.horn.read (mHornDelay));
						const double y = s + hornFb * back;
						ch.horn.push (bounded (y));
						s = y * mHornNorm;
					}
					x[c] += spkAmt * (s - x[c]);
				}
			}

			// The howl loop's return: what the speaker's cone puts out.
			if (mHowlOn)
				for (int c = 0; c < 2; ++c)
					mCh[static_cast<std::size_t> (c)].howl.push (howlTap[c]);

			// Post-filter.
			const bool postLowRun = mPostLowOn && mPostLowFade.running (mPostLowWant);
			const bool postHighRun = mPostHighOn && mPostHighFade.running (mPostHighWant);
			if (postLowRun || postHighRun)
			{
				const bool lowStart = mPostLowFade.starting (mPostLowWant), highStart = mPostHighFade.starting (mPostHighWant);
				if (postLowRun)
					mPostLowFade.advance (mPostLowWant, mBlockFadeStep);
				if (postHighRun)
					mPostHighFade.advance (mPostHighWant, mBlockFadeStep);
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					if (postLowRun)
					{
						if (lowStart)
							ch.postLow.reset ();
						x[c] = mPostLowFade.mix (x[c], ch.postLow.process (x[c]));
					}
					if (postHighRun)
					{
						if (highStart)
							ch.postHigh.reset ();
						x[c] = mPostHighFade.mix (x[c], ch.postHigh.process (x[c]));
					}
				}
			}

			// Space.
			if (mEchoOn)
			{
				// A new echo time is a 30 ms crossfade between two taps,
				// one at a time; a newer request waits for the current one.
				if (! mEchoTapMoving && mEchoDelay != mEchoTapA)
				{
					mEchoTapB = mEchoDelay;
					mEchoTapMix = 0.0;
					mEchoTapMoving = true;
				}
				if (mEchoTapMoving)
				{
					mEchoTapMix = std::min (1.0, mEchoTapMix + mEchoTapStep);
					if (mEchoTapMix >= 1.0)
					{
						mEchoTapA = mEchoTapB;
						mEchoTapMix = 0.0;
						mEchoTapMoving = false;
					}
				}
			}
			else
			{
				// Silent: jump, so switching it on starts at the right time.
				mEchoTapA = mEchoTapB = mEchoDelay;
				mEchoTapMix = 0.0;
				mEchoTapMoving = false;
			}
			if (mEchoOn || mRoomOn)
				for (int c = 0; c < 2; ++c)
				{
					Channel& ch = mCh[static_cast<std::size_t> (c)];
					const double s = x[c];
					double y = s;
					if (mEchoOn)
					{
						double e = ch.echo.read (mEchoTapA);
						if (mEchoTapMoving)
							e += mEchoTapMix * (ch.echo.read (mEchoTapB) - e);
						ch.echo.push (bounded (s + echoFb * ch.echoDamp.process (e)));
						y += mEchoGain * e;
					}
					if (mRoomOn)
					{
						double sum = 0.0;
						for (int k = 0; k < 4; ++k)
						{
							const double d = ch.comb[k].read (ch.combDelay[k]);
							ch.comb[k].push (bounded (s + 0.75 * ch.combDamp[k].process (d)));
							sum += d;
						}
						double a = sum * 0.25;
						for (int k = 0; k < 2; ++k)
						{
							const double d = ch.allpass[k].read (ch.allpassDelay[k]);
							const double w = a + 0.6 * d;
							ch.allpass[k].push (bounded (w));
							a = d - 0.6 * w;
						}
						y += room * 0.7 * a;
					}
					x[c] = y;
				}

			// Output: width, then mix against the CLEAN dry path, then trim.
			if (widthOn)
			{
				const double w = mWidth0 + widthStep * (i + 1);
				const double m = 0.5 * (x[0] + x[1]);
				const double sd = 0.5 * (x[0] - x[1]) * w;
				x[0] = m + sd;
				x[1] = m - sd;
			}
			if (mixOn)
			{
				const double mx = mMix0 + mixStep * (i + 1);
				x[0] = x[0] * mx + dry[0] * (1.0 - mx);
				x[1] = x[1] * mx + dry[1] * (1.0 - mx);
			}
			const double trim = mTrim0 + trimStep * (i + 1);

			// Bypass crossfades over 10 ms rather than clicking.
			const double bypassTarget = mBypass ? 1.0 : 0.0;
			if (mBypassMix != bypassTarget)
				mBypassMix = (mBypassMix < bypassTarget) ? std::min (1.0, mBypassMix + mBypassStep)
				                                         : std::max (0.0, mBypassMix - mBypassStep);
			// Fully bypassed, a howl is forgotten: it starts afresh on return.
			if (mBypassMix >= 1.0)
				mHowlRunning = false;

			for (int c = 0; c < nOut; ++c)
			{
				if (out[c] == nullptr)
					continue;
				double y = x[c] * trim;
				if (mBypassMix > 0.0)
					y = y * (1.0 - mBypassMix) + dry[c] * mBypassMix;
				out[c][f] = static_cast<float> (finiteOr0 (y));
			}
		}
		pos += n;
	}
}

//------------------------------------------------------------------------
// The howl loop's gain through the speaker: the band at the pitch times
// the speaker (model or IR, and its Amount), at its largest over
// 150 Hz - 8 kHz. The rattle and the horn are outside the loop (see the
// speaker in process()).
// Recomputed only when something it depends on moved.
//------------------------------------------------------------------------
void Dsp::updateHowlNorm ()
{
	const double amt = sm (kSpeakerAmount);
	const bool irOn = mSpeakerOn && usableIr (mIr) && (mIrWant || mIrFade.gain > 0.0);
	const bool fading = irOn && mIrFade.gain < 1.0;
	const double key[] = { sm (kHowlPitch), amt, sm (kSpeakerSize), sm (kSpeakerBox), sm (kSpeakerModes),
	                       mSpeakerOn ? 1.0 : 0.0, 0.0, irOn ? 1.0 : 0.0, fading ? 1.0 : 0.0,
	                       static_cast<double> (reinterpret_cast<std::uintptr_t> (mIr)), mFs };
	constexpr int kKeys = sizeof (key) / sizeof (key[0]);
	static_assert (kKeys == 11, "the key's length");
	if (std::equal (key, key + kKeys, mHowlKey) && ! mForceCoeffs)
		return;
	std::copy (key, key + kKeys, mHowlKey);

	const double fs = mFs;
	const Channel& ch = mCh[0];
	const double pitch = sm (kHowlPitch);
	double worst = 0.0;
	constexpr int kPoints = 96;
	for (int i = 0; i <= kPoints; ++i)
	{
		const double f = (i == kPoints) ? pitch : 150.0 * std::pow (8000.0 / 150.0, i / double (kPoints - 1));
		if (f >= 0.45 * fs)
			continue;
		const double band = std::abs (ch.howlBand.response (fs, f));
		double spk = 1.0;
		if (mSpeakerOn)
		{
			std::complex<double> m = ch.spkHigh.response (fs, f) * ch.spkBox.response (fs, f) * ch.spkLow.response (fs, f);
			if (sm (kSpeakerModes) > 0.0)
				m *= ch.spkMode[0].response (fs, f) * ch.spkMode[1].response (fs, f);
			double s = std::abs (m);
			if (irOn)
			{
				const double ir = mIr->magnitudeAt (f);
				s = fading ? std::max (s, ir) : ir;
			}
			spk = (1.0 - amt) + amt * s;
		}
		worst = std::max (worst, band * spk);
	}
	mHowlNorm = 1.0 / std::max (worst, 0.125);
}

//------------------------------------------------------------------------
// The panel's response screen.
//------------------------------------------------------------------------
void chainResponse (const double* p, double fs, const double* freqs, int count, double* outDb,
                    const std::complex<double>* irResponse)
{
	const bool useIr = irResponse != nullptr && static_cast<int> (p[kSpeakerType] + 0.5) == kSpeakerIr;
	Biquad low[4], high[4], honk, spkHigh, spkBox, spkMode[2], spkLow, postLow, postHigh;
	const int lowSlope = static_cast<int> (p[kLowCutSlope] + 0.5);
	const int highSlope = static_cast<int> (p[kHighCutSlope] + 0.5);
	const bool lowOn = p[kLowCut] > kCutOffLow, highOn = p[kHighCut] < kCutOffHigh;
	designCut (low, false, lowSlope, fs, p[kLowCut], p[kCornerResonance]);
	designCut (high, true, highSlope, fs, p[kHighCut], p[kCornerResonance]);
	honk.setPeak (fs, p[kHonkFreq], p[kHonkQ], p[kHonkGain]);
	const double amount = p[kSpeakerAmount];
	designSpeaker (spkHigh, spkBox, spkMode, spkLow, fs, p[kSpeakerSize], p[kSpeakerBox], p[kSpeakerModes]);
	postLow.setHighPass (fs, p[kPostLowCut], 0.70710678);
	postHigh.setLowPass (fs, p[kPostHighCut], 0.70710678);

	for (int i = 0; i < count; ++i)
	{
		const double f = freqs[i];
		std::complex<double> h (1.0, 0.0);
		if (lowOn)
			for (int s = 0; s < sectionsFor (lowSlope); ++s)
				h *= low[s].response (fs, f);
		if (highOn)
			for (int s = 0; s < sectionsFor (highSlope); ++s)
				h *= high[s].response (fs, f);
		if (p[kHonkGain] != 0.0)
			h *= honk.response (fs, f);
		if (amount > 0.0)
		{
			std::complex<double> s = spkHigh.response (fs, f) * spkBox.response (fs, f) * spkLow.response (fs, f);
			if (p[kSpeakerModes] > 0.0)
				s *= spkMode[0].response (fs, f) * spkMode[1].response (fs, f);
			if (useIr)
				s = irResponse[i];
			h *= 1.0 + amount * (s - 1.0);
		}
		if (p[kPostLowCut] > kCutOffLow)
			h *= postLow.response (fs, f);
		if (p[kPostHighCut] < kCutOffHigh)
			h *= postHigh.response (fs, f);
		outDb[i] = 20.0 * std::log10 (std::abs (h) + 1e-12) + p[kInputGain] + p[kOutputTrim];
	}
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
