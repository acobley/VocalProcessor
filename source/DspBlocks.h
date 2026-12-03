//------------------------------------------------------------------------
// VocalProcessor - the small parts every block is built from
//
// Biquads, one-poles, a delay line, a random source, a smoother and the
// envelope follower. Header-only and SDK-free, so the tests can use the
// same parts the plug-in does.
//------------------------------------------------------------------------

#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace VocalProcessor {

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;

//------------------------------------------------------------------------
/** Flush a denormal or a non-finite value. From SpyBand (Vocoder.cpp):
    one non-finite sample in a recursive filter otherwise stays in the
    recursion for good. Use it on STATE, never on the audio itself on the
    neutral path - it zeroes values below 1e-30, which would break the
    bit-identical pass-through for a very quiet input. */
inline double clean (double v)
{
	if (! std::isfinite (v))
		return 0.0;
	if (v > -1e-30 && v < 1e-30)
		return 0.0;
	return v;
}

/** The ceiling on anything written back into recursive state. +/-16 is
    about +24 dBFS, far above any musical level - SpyBand's and SpaceDub's
    figure. */
inline double bounded (double v)
{
	v = clean (v);
	if (v > 16.0)
		return 16.0;
	if (v < -16.0)
		return -16.0;
	return v;
}

/** Only NaN and infinity: what the audio itself is guarded with. */
inline double finiteOr0 (double v)
{
	return std::isfinite (v) ? v : 0.0;
}

inline double dbToGain (double db) { return std::pow (10.0, db / 20.0); }

inline double clampd (double v, double lo, double hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

//------------------------------------------------------------------------
/** xorshift32. Deterministic, so two runs from reset() are identical and
    the tests can compare them. */
class Random
{
public:
	explicit Random (std::uint32_t seed = 0x1234567u) { setSeed (seed); }
	void setSeed (std::uint32_t seed) { mState = seed ? seed : 0x9E3779B9u; }

	std::uint32_t nextU32 ()
	{
		std::uint32_t x = mState;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		mState = x;
		return x;
	}
	/** Uniform in [0, 1). */
	double uniform () { return (nextU32 () >> 8) * (1.0 / 16777216.0); }
	/** Uniform in [-1, 1). */
	double bipolar () { return uniform () * 2.0 - 1.0; }

private:
	std::uint32_t mState;
};

//------------------------------------------------------------------------
/** Transposed direct form II, double precision. Coefficients from the RBJ
    cookbook - the same family SpyBand's band filters came from. */
class Biquad
{
public:
	void reset () { z1 = z2 = 0.0; }

	double process (double x)
	{
		const double y = b0 * x + z1;
		z1 = bounded (b1 * x - a1 * y + z2);
		z2 = bounded (b2 * x - a2 * y);
		return y;
	}

	void setIdentity () { b0 = 1.0; b1 = b2 = a1 = a2 = 0.0; }

	void setLowPass (double fs, double f, double q)
	{
		const double w = kTwoPi * clampFreq (fs, f) / fs;
		const double c = std::cos (w), al = std::sin (w) / (2.0 * q);
		set ((1.0 - c) * 0.5, 1.0 - c, (1.0 - c) * 0.5, 1.0 + al, -2.0 * c, 1.0 - al);
	}

	void setHighPass (double fs, double f, double q)
	{
		const double w = kTwoPi * clampFreq (fs, f) / fs;
		const double c = std::cos (w), al = std::sin (w) / (2.0 * q);
		set ((1.0 + c) * 0.5, -(1.0 + c), (1.0 + c) * 0.5, 1.0 + al, -2.0 * c, 1.0 - al);
	}

	/** Constant 0 dB peak gain - SpyBand's band filter. */
	void setBandPass (double fs, double f, double q)
	{
		const double w = kTwoPi * clampFreq (fs, f) / fs;
		const double c = std::cos (w), al = std::sin (w) / (2.0 * q);
		set (al, 0.0, -al, 1.0 + al, -2.0 * c, 1.0 - al);
	}

	void setPeak (double fs, double f, double q, double gainDb)
	{
		const double A = std::pow (10.0, gainDb / 40.0);
		const double w = kTwoPi * clampFreq (fs, f) / fs;
		const double c = std::cos (w), al = std::sin (w) / (2.0 * q);
		set (1.0 + al * A, -2.0 * c, 1.0 - al * A, 1.0 + al / A, -2.0 * c, 1.0 - al / A);
	}

	/** First order, as a biquad, so a 6 dB/oct slope shares the cascade. */
	void setLowPass1 (double fs, double f)
	{
		const double k = std::tan (kPi * clampFreq (fs, f) / fs);
		set (k, k, 0.0, k + 1.0, k - 1.0, 0.0);
	}
	void setHighPass1 (double fs, double f)
	{
		const double k = std::tan (kPi * clampFreq (fs, f) / fs);
		set (1.0, -1.0, 0.0, k + 1.0, k - 1.0, 0.0);
	}

	/** Complex response at f. */
	std::complex<double> response (double fs, double f) const
	{
		const std::complex<double> e1 = std::polar (1.0, -kTwoPi * f / fs);
		const std::complex<double> e2 = e1 * e1;
		return (b0 + b1 * e1 + b2 * e2) / (1.0 + a1 * e1 + a2 * e2);
	}

	/** Magnitude response at f, for the tests. */
	double magnitude (double fs, double f) const
	{
		const double w = kTwoPi * f / fs;
		const double cr = std::cos (w), ci = -std::sin (w);
		const double c2r = std::cos (2 * w), c2i = -std::sin (2 * w);
		const double nr = b0 + b1 * cr + b2 * c2r, ni = b1 * ci + b2 * c2i;
		const double dr = 1.0 + a1 * cr + a2 * c2r, di = a1 * ci + a2 * c2i;
		return std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
	}

private:
	static double clampFreq (double fs, double f) { return clampd (f, 1.0, fs * 0.49); }

	void set (double nb0, double nb1, double nb2, double na0, double na1, double na2)
	{
		const double inv = 1.0 / na0;
		b0 = nb0 * inv; b1 = nb1 * inv; b2 = nb2 * inv;
		a1 = na1 * inv; a2 = na2 * inv;
	}

	double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0;
	double z1 = 0.0, z2 = 0.0;
};

//------------------------------------------------------------------------
class OnePoleLowPass
{
public:
	void setCutoff (double fs, double f) { k = 1.0 - std::exp (-kTwoPi * clampd (f, 0.01, fs * 0.49) / fs); }
	void reset (double v = 0.0) { y = v; }
	double process (double x) { y = clean (y + k * (x - y)); return y; }
	double value () const { return y; }

private:
	double k = 1.0;
	double y = 0.0;
};

//------------------------------------------------------------------------
/** The envelope follower from SpyBand (CSpyBand::setEnvChar / envFollow):
    exponential attack and release that reach 1 % of the way back in the
    given time. */
class EnvelopeFollower
{
public:
	void setTimes (double fs, double attackMs, double releaseMs)
	{
		mAttack  = std::exp (std::log (0.01) / (attackMs * fs * 0.001));
		mRelease = std::exp (std::log (0.01) / (releaseMs * fs * 0.001));
	}
	void reset () { mEnv = 0.0; }
	double process (double input)
	{
		const double tmp = (input > 0.0) ? input : -input;
		if (tmp > mEnv)
			mEnv = mAttack * (mEnv - tmp) + tmp;
		else
			mEnv = mRelease * (mEnv - tmp) + tmp;
		mEnv = clean (mEnv);
		return mEnv;
	}
	double value () const { return mEnv; }

private:
	double mAttack = 0.0, mRelease = 0.0, mEnv = 0.0;
};

//------------------------------------------------------------------------
/** A parameter smoother run at control rate (once per sub-block). It
    SNAPS to the target once close, so a neutral value is reached exactly
    and the blocks' "is this neutral?" tests are equalities. */
class Smoother
{
public:
	void setCoefficient (double k) { mK = k; }
	void snap (double v) { mValue = mTarget = v; }
	void setTarget (double v) { mTarget = v; }
	/** Move the value and keep the target - a block holding its last
	    setting while it fades out, or jumping in from Off. */
	void jump (double v) { mValue = v; }
	double target () const { return mTarget; }
	double value () const { return mValue; }

	/** One control-rate step. `scale` is the parameter's span, so the
	    snap threshold means the same for Hz and for fractions. */
	double step (double scale)
	{
		const double d = mTarget - mValue;
		if (std::fabs (d) <= 1e-6 * scale)
			mValue = mTarget;
		else
			mValue += mK * d;
		return mValue;
	}
	bool settled () const { return mValue == mTarget; }

private:
	double mK = 0.05;
	double mValue = 0.0;
	double mTarget = 0.0;
};

//------------------------------------------------------------------------
/** A block's own wet/dry fade, so a block that switches in or out at its
    neutral end ("Off") does not step: a filter inserted at 20 kHz from
    empty state is not a wire, and neither is one taken out. While the
    gain is above zero the block keeps running; once it is back at zero
    the block is skipped again and the path is bit-identical. */
struct BlockFade
{
	double gain = 0.0;

	bool running (bool on) const { return on || gain > 0.0; }
	/** True on the sample the block starts from silence: clear its state. */
	bool starting (bool on) const { return on && gain <= 0.0; }
	void advance (bool on, double step)
	{
		gain = on ? std::min (1.0, gain + step) : std::max (0.0, gain - step);
	}
	double mix (double dry, double wet) const
	{
		return (gain >= 1.0) ? wet : dry + gain * (wet - dry);
	}
};

//------------------------------------------------------------------------
/** A polyphase IIR half-band filter, for 2x up- and down-sampling: two
    chains of first-order allpasses at the LOW rate whose sum is a
    half-band low-pass with an equiripple stop band. The coefficients are
    designed at run time with Laurent de Soras' formulae (HIIR, after
    Valenzuela & Constantinides). Minimum phase: it costs group delay (a
    few samples, flat through the band), not latency a host could report.
    Measured in the scratch prototype: 4 coefficients at transition 0.1
    pass flat to 0.2 of the high rate; 3 at 0.25 stop -89 dB. */
class HalfBand
{
public:
	static constexpr int kMaxCoefs = 8;

	void design (int coefs, double transition)
	{
		coefs = std::max (1, std::min (kMaxCoefs, coefs));
		double k = std::tan ((1.0 - 2.0 * transition) * kPi * 0.25);
		k *= k;
		const double kk = std::pow (1.0 - k * k, 0.25);
		const double e = 0.5 * (1.0 - kk) / (1.0 + kk);
		const double e4 = e * e * e * e;
		const double q = e * (1.0 + e4 * (2.0 + e4 * (15.0 + 150.0 * e4)));
		const int order = 2 * coefs + 1;
		mNa = mNb = 0;
		for (int index = 0; index < coefs; ++index)
		{
			const int c = index + 1;
			double num = 0.0, term = 0.0;
			int sign = 1;
			for (int i = 0; i == 0 || std::fabs (term) > 1e-100; ++i, sign = -sign)
			{
				term = ipow (q, i * (i + 1)) * std::sin ((2 * i + 1) * c * kPi / order) * sign;
				num += term;
			}
			double den = 0.0;
			sign = -1;
			for (int i = 1; i == 1 || std::fabs (term) > 1e-100; ++i, sign = -sign)
			{
				term = ipow (q, i * i) * std::cos (2 * i * c * kPi / order) * sign;
				den += term;
			}
			const double ww = num * std::pow (q, 0.25) / (den + 0.5);
			const double w2 = ww * ww;
			const double x = std::sqrt ((1.0 - w2 * k) * (1.0 - w2 / k)) / (1.0 + w2);
			const double a = (1.0 - x) / (1.0 + x);
			if (index % 2 == 0)
				mA[mNa++].a = a;
			else
				mB[mNb++].a = a;
		}
		reset ();
	}

	void reset ()
	{
		for (auto& s : mA) s.x1 = s.y1 = 0.0;
		for (auto& s : mB) s.x1 = s.y1 = 0.0;
	}

	/** One sample in, two out, in time order. */
	void up (double x, double& first, double& second)
	{
		first = run (mA, mNa, x);
		second = run (mB, mNb, x);
	}

	/** Two samples in, in time order, one out. */
	double down (double first, double second)
	{
		return 0.5 * (run (mA, mNa, second) + run (mB, mNb, first));
	}

private:
	struct Stage
	{
		double a = 0.0, x1 = 0.0, y1 = 0.0;
	};
	static double run (Stage* s, int n, double x)
	{
		for (int i = 0; i < n; ++i)
		{
			const double y = s[i].a * (x - s[i].y1) + s[i].x1;
			s[i].x1 = x;
			s[i].y1 = bounded (y);
			x = y;
		}
		return x;
	}
	static double ipow (double x, int n)
	{
		double r = 1.0;
		for (; n > 0; n >>= 1, x *= x)
			if (n & 1)
				r *= x;
		return r;
	}

	Stage mA[kMaxCoefs], mB[kMaxCoefs];
	int mNa = 0, mNb = 0;
};

//------------------------------------------------------------------------
/** Power-of-two circular buffer with cubic (Hermite) fractional reads.
    Sized once, from setSampleRate, never on the audio thread. */
class DelayLine
{
public:
	void allocate (int minSamples)
	{
		int n = 1;
		while (n < minSamples + 4)
			n <<= 1;
		mBuf.assign (static_cast<std::size_t> (n), 0.0);
		mMask = n - 1;
		mWrite = 0;
	}
	void reset () { std::fill (mBuf.begin (), mBuf.end (), 0.0); mWrite = 0; }
	int capacity () const { return mMask - 3; }

	void push (double x)
	{
		mWrite = (mWrite + 1) & mMask;
		mBuf[static_cast<std::size_t> (mWrite)] = clean (x);
	}

	/** delay in samples, 0 = the sample just pushed. */
	double read (double delay) const
	{
		if (delay < 0.0)
			delay = 0.0;
		const double maxD = static_cast<double> (capacity ());
		if (delay > maxD)
			delay = maxD;
		const int id = static_cast<int> (delay);
		const double f = delay - id;
		const double xm1 = at (id - 1);
		const double x0 = at (id);
		const double x1 = at (id + 1);
		const double x2 = at (id + 2);
		const double c1 = 0.5 * (x1 - xm1);
		const double c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
		const double c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
		return ((c3 * f + c2) * f + c1) * f + x0;
	}

	double at (int delay) const
	{
		if (delay < 0)
			delay = 0;
		return mBuf[static_cast<std::size_t> ((mWrite - delay) & mMask)];
	}

	bool empty () const { return mBuf.empty (); }

private:
	std::vector<double> mBuf { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
	int mMask = 7;
	int mWrite = 0;
};

//------------------------------------------------------------------------
/** A smooth random value in [0, 1]: cosine interpolation between random
    points `rate` times a second. Used for fades, drift and the whistle's
    wander. */
class SmoothRandom
{
public:
	void reset (std::uint32_t seed)
	{
		mRng.setSeed (seed);
		mFrom = mRng.uniform ();
		mTo = mRng.uniform ();
		mPhase = 0.0;
	}
	double process (double fs, double rate)
	{
		mPhase += rate / fs;
		while (mPhase >= 1.0)
		{
			mPhase -= 1.0;
			mFrom = mTo;
			mTo = mRng.uniform ();
		}
		const double t = 0.5 - 0.5 * std::cos (kPi * mPhase);
		return mFrom + (mTo - mFrom) * t;
	}

private:
	Random mRng;
	double mFrom = 0.0, mTo = 0.0, mPhase = 0.0;
};

//------------------------------------------------------------------------
} // namespace VocalProcessor
