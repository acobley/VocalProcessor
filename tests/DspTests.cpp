//------------------------------------------------------------------------
// VocalProcessor - DSP, parameter and preset tests
//
// SDK-free: compiled straight against the DSP sources.
//
//     tests/run-tests.sh
//
// What is held here, and why:
//   * the parameter table's mappings at both ends and the middle;
//   * the default patch is a BIT-IDENTICAL pass-through, and every block
//     returns to bit-identical once put back to neutral;
//   * a negative control - half gain must FAIL the identity check, or the
//     check proves nothing;
//   * every block, switched on alone, actually changes the sound;
//   * smoothers never step more than ~1 % per sample;
//   * zero frames, null buffers and NaN input do not crash or poison;
//   * Levinson-Durbin and the vocoder's pitch tracking;
//   * every factory preset is in range and its output level is measured
//     and printed - a level that clips masks every other fault.
//------------------------------------------------------------------------

#include "AboutInfo.h"
#include "DenormalGuard.h"
#include "PresetHandoff.h"
#include "SpeakerIr.h"
#include "SpeechVocoder.h"
#include "VocalProcessorDsp.h"
#include "VocalProcessorLayout.h"
#include "VocalProcessorParams.h"
#include "VocalProcessorPresets.h"

#include <cmath>
#include <functional>
#include <cstdio>
#include <complex>
#include <cstring>
#include <set>
#include <string>
#include <vector>

using namespace VocalProcessor;

static int gFailures = 0;
static int gChecks = 0;

#define CHECK(cond, ...)                                                   \
	do {                                                                   \
		++gChecks;                                                         \
		if (! (cond)) {                                                    \
			++gFailures;                                                   \
			std::printf ("FAIL %s:%d: %s  ", __FILE__, __LINE__, #cond);   \
			std::printf (__VA_ARGS__);                                     \
			std::printf ("\n");                                            \
		}                                                                  \
	} while (0)

static bool near (double a, double b, double tol) { return std::fabs (a - b) <= tol; }

//------------------------------------------------------------------------
// Signals
//------------------------------------------------------------------------
struct Stereo
{
	std::vector<float> l, r;
	int frames () const { return static_cast<int> (l.size ()); }
};

static Stereo noiseSignal (double fs, double seconds, double peak = 0.25)
{
	Stereo s;
	const int n = static_cast<int> (fs * seconds);
	s.l.resize (static_cast<std::size_t> (n));
	s.r.resize (static_cast<std::size_t> (n));
	Random rng (77);
	for (int i = 0; i < n; ++i)
	{
		s.l[static_cast<std::size_t> (i)] = static_cast<float> (peak * rng.bipolar ());
		s.r[static_cast<std::size_t> (i)] = static_cast<float> (peak * rng.bipolar ());
	}
	return s;
}

/** A synthetic talker: a 120 Hz glottal pulse train with vibrato, three
    formants that change vowel each syllable, an 's' every third syllable,
    then a second of silence so the talk gate closes. Peak -12 dBFS. */
static Stereo voiceSignal (double fs, double voiceSeconds = 2.4, double silence = 1.0, bool voiceBandHiss = false)
{
	const int nv = static_cast<int> (fs * voiceSeconds);
	const int n = nv + static_cast<int> (fs * silence);
	std::vector<double> v (static_cast<std::size_t> (n), 0.0);

	const double formants[3][3] = { { 730, 1090, 2440 }, { 270, 2290, 3010 }, { 300, 870, 2240 } };
	// The 's' is all the noise above 4 kHz, so its share of the level
	// grows with the host rate: at 96 kHz most of it is above 20 kHz.
	// The presets' levels were matched on it at 44.1 kHz. With
	// voiceBandHiss it is 4 to 9 kHz at every rate, as a voice's is.
	Biquad f[3], hiss, hissTop[2];
	hiss.setHighPass (fs, 4000.0, 0.7);
	hissTop[0].setLowPass (fs, 9000.0, 0.5412);
	hissTop[1].setLowPass (fs, 9000.0, 1.3066);
	OnePoleLowPass glottal;
	glottal.setCutoff (fs, 800.0);
	Random rng (5);

	const int syl = static_cast<int> (0.3 * fs), on = static_cast<int> (0.22 * fs), ramp = static_cast<int> (0.02 * fs);
	double phase = 0.0;
	int vowel = -1;
	for (int i = 0; i < nv; ++i)
	{
		const int s = i / syl, k = i % syl;
		if (s % 3 != vowel)
		{
			vowel = s % 3;
			for (int j = 0; j < 3; ++j)
				f[j].setBandPass (fs, formants[vowel][j], 8.0);
		}
		double env = 0.0;
		if (k < on)
			env = (k < ramp) ? double (k) / ramp : (k > on - ramp ? double (on - k) / ramp : 1.0);

		const double f0 = 120.0 * (1.0 + 0.05 * std::sin (kTwoPi * 0.5 * i / fs));
		phase += f0 / fs;
		double pulse = 0.0;
		if (phase >= 1.0)
		{
			phase -= 1.0;
			pulse = 1.0;
		}
		const double g = glottal.process (pulse * 20.0);
		double y = (f[0].process (g) * 1.0 + f[1].process (g) * 0.5 + f[2].process (g) * 0.25) * env;
		if (s % 3 == 2 && k < static_cast<int> (0.06 * fs))
		{
			const double h = hiss.process (rng.bipolar ());
			y += 0.3 * (voiceBandHiss ? hissTop[1].process (hissTop[0].process (h)) : h);
		}
		v[static_cast<std::size_t> (i)] = y;
	}
	double peak = 0.0;
	for (double x : v)
		peak = std::max (peak, std::fabs (x));
	const double scale = dbToGain (-12.0) / peak;
	Stereo out;
	out.l.resize (static_cast<std::size_t> (n));
	out.r.resize (static_cast<std::size_t> (n));
	for (int i = 0; i < n; ++i)
		out.l[static_cast<std::size_t> (i)] = out.r[static_cast<std::size_t> (i)] =
			static_cast<float> (v[static_cast<std::size_t> (i)] * scale);
	return out;
}

/** Run the DSP over a whole signal in blocks of an awkward size. */
static Stereo run (Dsp& dsp, const Stereo& in, int block = 333)
{
	Stereo out;
	out.l.assign (in.l.size (), 0.0f);
	out.r.assign (in.r.size (), 0.0f);
	for (int pos = 0; pos < in.frames (); pos += block)
	{
		const int n = std::min (block, in.frames () - pos);
		const float* ip[2] = { in.l.data () + pos, in.r.data () + pos };
		float* op[2] = { out.l.data () + pos, out.r.data () + pos };
		dsp.process (ip, 2, op, 2, n);
	}
	return out;
}

static bool identical (const Stereo& a, const Stereo& b, int from = 0)
{
	if (a.frames () != b.frames ())
		return false;
	const std::size_t off = static_cast<std::size_t> (from);
	const std::size_t bytes = sizeof (float) * (a.l.size () - off);
	return std::memcmp (a.l.data () + off, b.l.data () + off, bytes) == 0
	    && std::memcmp (a.r.data () + off, b.r.data () + off, bytes) == 0;
}

static double peakDb (const Stereo& s, int from = 0, int to = -1)
{
	if (to < 0)
		to = s.frames ();
	double p = 0.0;
	for (int i = from; i < to; ++i)
		p = std::max (p, std::max (std::fabs (double (s.l[static_cast<std::size_t> (i)])),
		                           std::fabs (double (s.r[static_cast<std::size_t> (i)]))));
	return 20.0 * std::log10 (p + 1e-20);
}

static double rmsDb (const Stereo& s, int from = 0, int to = -1)
{
	if (to < 0)
		to = s.frames ();
	double e = 0.0;
	for (int i = from; i < to; ++i)
	{
		const double l = s.l[static_cast<std::size_t> (i)], r = s.r[static_cast<std::size_t> (i)];
		e += l * l + r * r;
	}
	return 10.0 * std::log10 (e / (2.0 * std::max (1, to - from)) + 1e-30);
}

static bool allFinite (const Stereo& s)
{
	for (std::size_t i = 0; i < s.l.size (); ++i)
		if (! std::isfinite (s.l[i]) || ! std::isfinite (s.r[i]))
			return false;
	return true;
}

static void setPlain (Dsp& dsp, ParamID id, double plain)
{
	dsp.setNormalized (id, kParams[id].toNormalized (plain));
}

static void setDefaults (Dsp& dsp)
{
	for (ParamID id = 0; id < kNumParams; ++id)
		dsp.setNormalized (id, kParams[id].defaultNormalized ());
}

static void loadPreset (Dsp& dsp, int index)
{
	double v[kNumParams];
	factoryPresetValues (index, v);
	for (ParamID id = 0; id < kNumParams; ++id)
		dsp.setNormalized (id, v[id]);
}

//------------------------------------------------------------------------
static void testParamTable ()
{
	std::printf ("-- parameter table\n");
	std::set<std::string> titles;
	for (ParamID id = 0; id < kNumParams; ++id)
	{
		const ParamDef& d = kParams[id];
		CHECK (d.id == id, "row %u has id %u", id, d.id);
		CHECK (d.title != nullptr && d.title[0] != '\0', "id %u has no title", id);
		CHECK (d.units != nullptr, "id %u has null units", id);
		CHECK (titles.insert (d.title).second, "duplicate title %s", d.title);
		CHECK (d.plainDefault >= d.plainMin && d.plainDefault <= d.plainMax, "%s default out of range", d.title);
		CHECK (d.toPlain (0.0) == d.plainMin, "%s toPlain(0)", d.title);
		CHECK (d.toPlain (1.0) == d.plainMax, "%s toPlain(1)", d.title);
		CHECK (near (d.toPlain (d.defaultNormalized ()), d.plainDefault, 1e-9 * (1 + std::fabs (d.plainDefault))),
		       "%s default does not round-trip", d.title);
		CHECK (d.toInternal (0.0) == d.internalMin && d.toInternal (1.0) == d.internalMax, "%s internal ends", d.title);
		if (d.names != nullptr)
			for (int i = 0; i <= d.stepCount; ++i)
				CHECK (d.names[i] != nullptr, "%s name %d", d.title, i);
	}
	CHECK (kNumParams == 76, "kNumParams %d", int (kNumParams));
	CHECK (kBypass == 1000 && paramDef (kBypass).id == kBypass, "bypass");
	CHECK (paramDef (999).title[0] == '\0', "an unknown id must map to the empty def");

	// The middle of a log taper is the geometric mean.
	CHECK (near (kParams[kLowCut].toPlain (0.5), 200.0, 1e-9), "low cut middle %f", kParams[kLowCut].toPlain (0.5));
	CHECK (near (kParams[kHighCut].toPlain (0.5), std::sqrt (500.0 * 20000.0), 1e-6), "high cut middle");
	CHECK (near (kParams[kInputGain].toPlain (0.5), 0.0, 1e-12), "input gain middle");
	CHECK (near (kParams[kModDepth].toInternal (0.5), 0.5, 1e-12), "%% becomes a fraction");
	CHECK (kParams[kBias].toInternal (0.0) == -1.0, "bias bottom");
	CHECK (near (kParams[kWobbleDepth].toInternal (1.0), 0.02, 1e-15), "wobble top is 2 %%");
	CHECK (kParams[kBits].toPlain (0.5) == 13.0, "bits middle %f", kParams[kBits].toPlain (0.5));
	CHECK (kParams[kLowCutSlope].toPlain (1.0 / 3.0) == 1.0, "slope step");
	CHECK (kParams[kVocoderOrder].toPlain (kParams[kVocoderOrder].toNormalized (10.0)) == 10.0, "order 10");

	char buf[64];
	formatValue (kParams[kLowCut], 0.0, buf, sizeof buf);
	CHECK (std::strcmp (buf, "Off") == 0, "low cut at 0 reads '%s'", buf);
	formatValue (kParams[kBits], 1.0, buf, sizeof buf);
	CHECK (std::strcmp (buf, "Off") == 0, "bits at top reads '%s'", buf);
	formatValue (kParams[kHighCutSlope], 1.0, buf, sizeof buf);
	CHECK (std::strcmp (buf, "48 dB/oct") == 0, "slope reads '%s'", buf);
	formatValue (kParams[kLowCut], kParams[kLowCut].toNormalized (300.0), buf, sizeof buf);
	CHECK (std::strcmp (buf, "300") == 0, "300 Hz reads '%s'", buf);
	double n = -1.0;
	CHECK (parseValue (kParams[kHighCut], "3.4k", n) && near (kParams[kHighCut].toPlain (n), 3400.0, 1e-6), "parse 3.4k");
	CHECK (parseValue (kParams[kCurve], "Fold", n) && kParams[kCurve].toPlain (n) == kCurveFold, "parse Fold");
}

//------------------------------------------------------------------------
static void testPassThrough ()
{
	std::printf ("-- pass-through\n");
	for (double fs : { 44100.0, 48000.0, 96000.0 })
	{
		Dsp dsp;
		dsp.setSampleRate (fs);
		const Stereo in = noiseSignal (fs, 1.5);
		const Stereo out = run (dsp, in);
		CHECK (identical (in, out), "default patch at %.0f Hz is not bit-identical", fs);
	}

	// The voice too, which crosses the talk gate both ways.
	{
		Dsp dsp;
		dsp.setSampleRate (44100.0);
		const Stereo in = voiceSignal (44100.0);
		const Stereo out = run (dsp, in, 64);
		CHECK (identical (in, out), "default patch is not bit-identical on the voice");
		std::printf ("   default patch output: peak %.2f dBFS for a %.2f dBFS input (unity)\n",
		             peakDb (out), peakDb (in));
	}

	// NEGATIVE CONTROL: the same comparison must fail at half gain.
	{
		Dsp dsp;
		dsp.setSampleRate (44100.0);
		setPlain (dsp, kInputGain, -6.0206);
		dsp.snapToTargets ();
		const Stereo in = noiseSignal (44100.0, 0.5);
		const Stereo out = run (dsp, in);
		CHECK (! identical (in, out), "half gain passed the identity check - the check is broken");
		CHECK (near (peakDb (out) - peakDb (in), -6.0206, 0.01), "half gain is %.3f dB", peakDb (out) - peakDb (in));
	}
}

//------------------------------------------------------------------------
// Each block alone: on, it must change the sound and stay finite; put
// back to neutral, the chain must be bit-identical again.
//------------------------------------------------------------------------
struct BlockCase
{
	const char* name;
	std::vector<PresetValue> on;
};

static void testBlocks ()
{
	std::printf ("-- each block alone\n");
	const std::vector<BlockCase> cases = {
		{ "Input",        { { kInputGain, 6 } } },
		{ "Low cut",      { { kLowCut, 400 }, { kLowCutSlope, kSlope48 }, { kCornerResonance, 50 } } },
		{ "High cut",     { { kHighCut, 2000 }, { kHighCutSlope, kSlope6 } } },
		{ "Honk",         { { kHonkGain, 9 }, { kHonkFreq, 1500 } } },
		{ "Leveller",     { { kThreshold, -30 }, { kRatio, 8 } } },
		{ "Drive soft",   { { kDrive, 18 } } },
		{ "Drive tube",   { { kDrive, 18 }, { kCurve, kCurveTube }, { kDriveSag, 80 }, { kDriveTilt, -60 } } },
		{ "Drive fold",   { { kDrive, 30 }, { kCurve, kCurveFold } } },
		{ "Drive rect",   { { kDrive, 6 }, { kCurve, kCurveRectify }, { kBias, -50 } } },
		{ "Ring mod",     { { kModDepth, 100 }, { kAmRing, 100 }, { kCarrierFreq, 200 } } },
		{ "Freq shift",   { { kFreqShift, 120 } } },
		{ "Codec",        { { kCodecRate, 6000 }, { kBits, 6 }, { kCompanding, 100 } } },
		{ "Codec no AA",  { { kCodecRate, 4000 }, { kAntiAlias, 0 } } },
		{ "LPC vocoder",  { { kVocoderAmount, 100 } } },
		{ "Robot",        { { kVocoderAmount, 100 }, { kVocoderMode, kVocoderRobot } } },
		{ "Fade",         { { kFadeDepth, 80 }, { kFadeRate, 2 }, { kFadeSelectivity, 100 } } },
		{ "Dropouts",     { { kDropouts, 5 }, { kDropoutLength, 100 }, { kDropoutFill, kFillHold } } },
		{ "Wobble",       { { kWobbleDepth, 2 }, { kWobbleRate, 4 } } },
		{ "Hiss",         { { kHissLevel, -30 }, { kHissColour, 60 } } },
		{ "Hum",          { { kHumLevel, -30 }, { kHumBuzz, 100 } } },
		{ "Crackle",      { { kCrackleDensity, 40 }, { kCrackleLevel, -20 } } },
		{ "Whistle",      { { kWhistleLevel, -30 }, { kWhistleDrift, 100 }, { kWhistleKeying, 100 } } },
		{ "Speaker",      { { kSpeakerAmount, 100 }, { kSpeakerSize, 4 } } },
		{ "Horn",         { { kSpeakerAmount, 100 }, { kHornLength, 60 }, { kHornFeedback, 95 }, { kRattle, 100 }, { kSpeakerModes, 100 } } },
		{ "Post filter",  { { kPostLowCut, 500 }, { kPostHighCut, 3000 } } },
		{ "Echo",         { { kEchoLevel, -6 }, { kEchoFeedback, 90 }, { kEchoTime, 100 } } },
		{ "Room",         { { kRoom, 100 } } },
		{ "Width",        { { kWidth, 0 } } },
		{ "Mix",          { { kMix, 50 }, { kDrive, 24 }, { kCurve, kCurveHard } } },
		{ "Trim",         { { kOutputTrim, -3 } } },
	};

	const double fs = 44100.0;
	const Stereo in = noiseSignal (fs, 3.0, 0.3);
	const int third = in.frames () / 3;
	for (const auto& bc : cases)
	{
		Dsp dsp;
		dsp.setSampleRate (fs);
		for (const auto& pv : bc.on)
			setPlain (dsp, pv.id, pv.plain);
		dsp.snapToTargets ();

		Stereo out;
		out.l.assign (in.l.size (), 0.0f);
		out.r.assign (in.r.size (), 0.0f);
		for (int pos = 0; pos < in.frames (); pos += 256)
		{
			if (pos >= third && pos < third + 256)
				setDefaults (dsp);   // back to neutral, smoothly
			const int n = std::min (256, in.frames () - pos);
			const float* ip[2] = { in.l.data () + pos, in.r.data () + pos };
			float* op[2] = { out.l.data () + pos, out.r.data () + pos };
			dsp.process (ip, 2, op, 2, n);
		}

		bool changedSound = false;
		for (int i = 0; i < third && ! changedSound; ++i)
			changedSound = out.l[static_cast<std::size_t> (i)] != in.l[static_cast<std::size_t> (i)];
		CHECK (changedSound, "%s: switching it on did nothing", bc.name);
		CHECK (allFinite (out), "%s: non-finite output", bc.name);
		CHECK (peakDb (out, 0, third) < 24.0, "%s: peak %.1f dBFS", bc.name, peakDb (out, 0, third));
		CHECK (identical (in, out, 2 * third), "%s: not bit-identical after returning to neutral", bc.name);
	}
}

//------------------------------------------------------------------------
static void testSmoothing ()
{
	std::printf ("-- smoothing\n");
	Dsp dsp;
	dsp.setSampleRate (44100.0);
	setPlain (dsp, kOutputTrim, -24.0);
	dsp.snapToTargets ();

	const int n = 44100;
	std::vector<float> dc (static_cast<std::size_t> (n), 0.01f), o (static_cast<std::size_t> (n), 0.0f);
	const float* ip[2] = { dc.data (), dc.data () };
	float* op[2] = { o.data (), o.data () };
	dsp.process (ip, 2, op, 1, 100);
	setPlain (dsp, kOutputTrim, 24.0);   // a 48 dB jump
	dsp.process (ip, 2, op, 1, n);

	double worst = 0.0;
	for (int i = 1; i < n; ++i)
	{
		const double a = o[static_cast<std::size_t> (i - 1)], b = o[static_cast<std::size_t> (i)];
		worst = std::max (worst, std::fabs (b - a) / std::max (1e-12, std::fabs (a)));
	}
	std::printf ("   48 dB trim jump: worst step %.3f %% per sample\n", 100.0 * worst);
	CHECK (worst <= 0.01, "trim smoother stepped %.3f %% in one sample", 100.0 * worst);
	CHECK (near (o[static_cast<std::size_t> (n - 1)], 0.01 * dbToGain (24.0), 1e-4), "trim did not arrive");
}

//------------------------------------------------------------------------
static void testRobustness ()
{
	std::printf ("-- robustness\n");
	Dsp dsp;
	dsp.setSampleRate (48000.0);
	loadPreset (dsp, 3);   // the loud hailer: horn feedback, echo, drive
	dsp.snapToTargets ();

	float buf[2][64] = {};
	float* op[2] = { buf[0], buf[1] };
	const float* ip[2] = { buf[0], buf[1] };
	dsp.process (ip, 2, op, 2, 0);
	dsp.process (nullptr, 0, op, 2, 64);
	float* half[2] = { buf[0], nullptr };
	dsp.process (ip, 2, half, 2, 64);
	dsp.process (ip, 2, nullptr, 2, 64);
	dsp.process (ip, 1, op, 1, 64);
	CHECK (true, "null buffers and zero frames survived");

	// A NaN and an infinity in the input must not poison the chain.
	Stereo in = noiseSignal (48000.0, 0.5);
	in.l[100] = std::nanf ("");
	in.r[200] = INFINITY;
	in.l[300] = -INFINITY;
	const Stereo out = run (dsp, in);
	CHECK (allFinite (out), "non-finite input leaked through");
	CHECK (rmsDb (out, out.frames () / 2) > -60.0, "chain went silent after the NaN");

	// And at the default patch a sanitised NaN is silence, the rest exact.
	Dsp clean;
	clean.setSampleRate (48000.0);
	const Stereo o2 = run (clean, in);
	CHECK (o2.l[100] == 0.0f && o2.l[101] == in.l[101], "NaN not replaced by silence");

	CHECK (ScopedFlushDenormals::supported (), "no denormal guard on this architecture");
}

//------------------------------------------------------------------------
static void testLpc ()
{
	std::printf ("-- LPC\n");
	// An AR(2) resonance, recovered by Levinson.
	const double a1 = -1.6, a2 = 0.8;
	Random rng (9);
	std::vector<double> x (20000, 0.0);
	for (std::size_t n = 2; n < x.size (); ++n)
		x[n] = rng.bipolar () - a1 * x[n - 1] - a2 * x[n - 2];
	double r[3] = { 0, 0, 0 };
	for (int lag = 0; lag < 3; ++lag)
		for (std::size_t n = static_cast<std::size_t> (lag); n < x.size (); ++n)
			r[lag] += x[n] * x[n - static_cast<std::size_t> (lag)];
	double k[3], a[3];
	levinsonDurbin (r, 2, k, a);
	CHECK (near (a[1], a1, 0.03) && near (a[2], a2, 0.03), "Levinson got %.3f %.3f", a[1], a[2]);
	double a2b[3];
	reflectionToPredictor (k, 2, a2b);
	CHECK (near (a2b[1], a[1], 1e-12) && near (a2b[2], a[2], 1e-12), "step-up disagrees with Levinson");

	// The vocoder on the synthetic voice: voiced frames, the right pitch,
	// and a level near the input's at every host rate. Its 's' is kept to
	// 4-9 kHz: with full-band noise the test read the vocoder 5 dB quiet
	// at 96 kHz (10 dB at 192), only because the noise above 20 kHz grew
	// with the rate. The vocoder itself is band-limited at about 4.6 kHz,
	// as a speech codec is, whatever the host rate.
	double lowest = 0.0, highest = -300.0;
	for (double fs : { 44100.0, 48000.0, 88200.0, 96000.0, 192000.0 })
	{
		SpeechVocoder v;
		v.setSampleRate (fs);
		v.setSettings (kVocoderLpc, 20.0, 10, 100.0);
		VoicedDetector det;
		det.setSampleRate (fs);
		const Stereo in = voiceSignal (fs, 1.2, 0.0, true);
		std::vector<float> o (in.l.size ());
		int voicedFrames = 0, frames = 0, goodPitch = 0;
		bool lastVoiced = false;
		int lastPeriod = 0;
		for (int i = 0; i < in.frames (); ++i)
		{
			const bool vd = det.process (in.l[static_cast<std::size_t> (i)]);
			o[static_cast<std::size_t> (i)] = static_cast<float> (v.process (in.l[static_cast<std::size_t> (i)], vd));
			if (v.lastFrameVoiced () != lastVoiced || v.lastPeriod () != lastPeriod || i % 882 == 0)
			{
				lastVoiced = v.lastFrameVoiced ();
				lastPeriod = v.lastPeriod ();
			}
			if (i % static_cast<int> (0.02 * fs) == 0 && i > 0)
			{
				++frames;
				if (v.lastFrameVoiced ())
				{
					++voicedFrames;
					const double f0 = v.internalRate () / v.lastPeriod ();
					if (f0 > 105.0 && f0 < 135.0)
						++goodPitch;
				}
			}
		}
		Stereo so;
		so.l = o;
		so.r = o;
		const double gain = rmsDb (so) - rmsDb (in);
		std::printf ("   %.0f Hz: decimate by %d to %.0f Hz, %d/%d frames voiced, %d with pitch 105-135 Hz, level %+.1f dB\n",
		             fs, v.decimation (), v.internalRate (), voicedFrames, frames, goodPitch, gain);
		CHECK (allFinite (so), "LPC output not finite at %.0f", fs);
		CHECK (voicedFrames > frames / 3, "too few voiced frames at %.0f", fs);
		CHECK (goodPitch > voicedFrames * 3 / 4, "pitch wrong at %.0f", fs);
		CHECK (std::fabs (gain) < 2.0, "LPC level off by %.1f dB at %.0f", gain, fs);
		lowest = std::min (lowest, gain);
		highest = std::max (highest, gain);
	}
	CHECK (highest - lowest < 1.5, "LPC level varies %.1f dB across host rates", highest - lowest);

	// Robot mode makes sound at about the voice's level.
	{
		SpeechVocoder v;
		v.setSampleRate (44100.0);
		v.setSettings (kVocoderRobot, 20.0, 16, 90.0);
		VoicedDetector det;
		det.setSampleRate (44100.0);
		const Stereo in = voiceSignal (44100.0, 1.2, 0.0);
		Stereo so = in;
		for (int i = 0; i < in.frames (); ++i)
			so.l[static_cast<std::size_t> (i)] = so.r[static_cast<std::size_t> (i)] =
				static_cast<float> (v.process (in.l[static_cast<std::size_t> (i)], det.process (in.l[static_cast<std::size_t> (i)])));
		const double gain = rmsDb (so, in.frames () / 2) - rmsDb (in, in.frames () / 2);
		std::printf ("   robot: level %+.1f dB\n", gain);
		CHECK (allFinite (so) && std::fabs (gain) < 6.0, "robot level %+.1f dB", gain);
	}
}

//------------------------------------------------------------------------
static void testPresets ()
{
	std::printf ("-- factory presets\n");
	const int count = factoryPresetCount ();
	CHECK (count == 16, "preset count %d", count);
	std::set<std::string> names;
	for (int p = 0; p < count; ++p)
	{
		CHECK (names.insert (factoryPresetName (p)).second, "duplicate preset name %s", factoryPresetName (p));
		int n = 0;
		const PresetValue* list = factoryPresetList (p, n);
		std::set<ParamID> ids;
		for (int i = 0; i < n; ++i)
		{
			const ParamDef& d = paramDef (list[i].id);
			CHECK (list[i].id < kNumParams, "%s: bad id", factoryPresetName (p));
			CHECK (ids.insert (list[i].id).second, "%s: %s twice", factoryPresetName (p), d.title);
			CHECK (list[i].plain >= d.plainMin && list[i].plain <= d.plainMax,
			       "%s: %s = %g outside %g..%g", factoryPresetName (p), d.title, list[i].plain, d.plainMin, d.plainMax);
		}
		// Both index conventions decode to the same preset.
		CHECK (presetIndexFromNormalized (presetNormalizedFromIndex (p)) == p, "VST3 index %d", p);
		CHECK (presetIndexFromNormalized (static_cast<float> (p) / static_cast<float> (count)) == p, "AU index %d", p);
	}
	CHECK (presetIndexFromNormalized (-1.0) == 0 && presetIndexFromNormalized (2.0) == count - 1, "index clamps");

	// Level of each preset on the synthetic voice. The voice is -12 dBFS
	// peak; the aim is a similar loudness out, and never a clip.
	const double fs = 44100.0;
	const Stereo in = voiceSignal (fs);
	const int voiceEnd = static_cast<int> (2.4 * fs);
	const double inRms = rmsDb (in, 0, voiceEnd);
	std::printf ("   input: peak %.1f dBFS, RMS %.1f dBFS\n", peakDb (in), inRms);
	std::printf ("   %-24s %8s %9s %10s\n", "preset", "peak", "RMS diff", "after end");
	for (int p = 0; p < count; ++p)
	{
		Dsp dsp;
		dsp.setSampleRate (fs);
		loadPreset (dsp, p);
		dsp.reset ();
		const Stereo out = run (dsp, in, 512);
		const double pk = peakDb (out, 0, voiceEnd);
		const double diff = rmsDb (out, 0, voiceEnd) - inRms;
		const double after = rmsDb (out, voiceEnd + static_cast<int> (0.25 * fs), voiceEnd + static_cast<int> (0.45 * fs));
		std::printf ("   %-24s %6.1f dB %+7.1f dB %7.1f dB\n", factoryPresetName (p), pk, diff, after);
		CHECK (allFinite (out), "%s: non-finite", factoryPresetName (p));
		CHECK (pk < -1.0, "%s: peaks at %.1f dBFS", factoryPresetName (p), pk);
		CHECK (std::fabs (diff) < 1.5, "%s: level is %+.1f dB from the input", factoryPresetName (p), diff);
	}

	// Other rates: every preset stays finite and does not clip.
	for (double rate : { 22050.0, 48000.0, 96000.0 })
		for (int p = 0; p < count; ++p)
		{
			Dsp dsp;
			dsp.setSampleRate (rate);
			loadPreset (dsp, p);
			dsp.reset ();
			const Stereo vin = voiceSignal (rate, 1.2, 0.3);
			const Stereo out = run (dsp, vin, 480);
			CHECK (allFinite (out) && peakDb (out) < 0.0, "%s at %.0f Hz: peak %.1f", factoryPresetName (p), rate, peakDb (out));
		}
}

//------------------------------------------------------------------------
static void testSquelch ()
{
	std::printf ("-- squelch and beep\n");
	const double fs = 44100.0;
	const Stereo in = voiceSignal (fs);
	const int voiceEnd = static_cast<int> (2.4 * fs);

	const auto tailEnergy = [&] (double tailMs, double beepDb) {
		Dsp dsp;
		dsp.setSampleRate (fs);
		setPlain (dsp, kSquelchTail, tailMs);
		setPlain (dsp, kTailLevel, -12.0);
		setPlain (dsp, kBeepLevel, beepDb);
		dsp.snapToTargets ();
		const Stereo out = run (dsp, in, 256);
		// The gate hangs on 220 ms; look just after.
		return rmsDb (out, voiceEnd + static_cast<int> (0.25 * fs), voiceEnd + static_cast<int> (0.6 * fs));
	};
	const double none = tailEnergy (0.0, -90.0);
	const double tail = tailEnergy (300.0, -90.0);
	const double beep = tailEnergy (0.0, -12.0);
	std::printf ("   after the voice: nothing %.1f dB, tail %.1f dB, beep %.1f dB\n", none, tail, beep);
	CHECK (tail > none + 30.0, "no squelch tail after the voice");
	CHECK (beep > none + 30.0, "no beep after the voice");
}

//------------------------------------------------------------------------
// Noise-filled dropouts follow the level they replace. THE_LAB, 2026-11-28:
// a fixed -20 dBFS fill burst 35 dB over the hiss on an idle channel.
//------------------------------------------------------------------------
static void testDropoutFill ()
{
	std::printf ("-- dropout noise fill\n");
	const double fs = 48000.0;
	const auto make = [&] (Dsp& dsp) {
		dsp.setSampleRate (fs);
		setPlain (dsp, kDropouts, 5.0);
		setPlain (dsp, kDropoutLength, 40.0);
		setPlain (dsp, kDropoutFill, kFillNoise);
		dsp.snapToTargets ();
	};

	// Silence in: a dropout has nothing to replace, so silence out.
	{
		Dsp dsp;
		make (dsp);
		Stereo in;
		in.l.assign (static_cast<std::size_t> (3 * fs), 0.0f);
		in.r = in.l;
		const Stereo out = run (dsp, in);
		CHECK (peakDb (out) < -200.0, "dropout fill on silence: peak %.1f dBFS", peakDb (out));
	}

	// A quiet -40 dBFS tone: the loudest 10 ms (inside dropouts) stays under it.
	{
		Dsp dsp;
		make (dsp);
		const int n = static_cast<int> (3 * fs);
		Stereo in;
		in.l.resize (static_cast<std::size_t> (n));
		for (int i = 0; i < n; ++i)
			in.l[static_cast<std::size_t> (i)] = static_cast<float> (0.01 * std::sin (2.0 * 3.141592653589793 * 1000.0 * i / fs));
		in.r = in.l;
		const Stereo out = run (dsp, in);
		const double tone = rmsDb (in);
		double worst = -300.0;
		const int w = static_cast<int> (0.01 * fs);
		for (int pos = w; pos + w <= n; pos += w)
			worst = std::max (worst, rmsDb (out, pos, pos + w));
		std::printf ("   tone %.1f dB, loudest 10 ms %.1f dB\n", tone, worst);
		CHECK (worst < tone + 0.5, "dropout fill louder than the tone it replaces: %.1f dB", worst - tone);
		CHECK (allFinite (out), "dropout fill: non-finite output");
	}
}

//------------------------------------------------------------------------
// Drive aliasing. THE_LAB, 2026-11-28: at 1x a hard curve folded a 10 kHz
// tone's harmonics back to junk 6.7 dB under it. The curve now runs at 4x
// with ADAA; whatever folds back below 16 kHz must sit 40 dB under the
// loudest harmonic, for every curve. The old code read -16 to +5 dB.
//------------------------------------------------------------------------
static void fftInPlace (std::vector<std::complex<double>>& a)
{
	const std::size_t n = a.size ();
	for (std::size_t i = 1, j = 0; i < n; ++i)
	{
		std::size_t bit = n >> 1;
		for (; j & bit; bit >>= 1)
			j ^= bit;
		j ^= bit;
		if (i < j)
			std::swap (a[i], a[j]);
	}
	for (std::size_t len = 2; len <= n; len <<= 1)
	{
		const std::complex<double> w = std::polar (1.0, -2.0 * 3.141592653589793 / static_cast<double> (len));
		for (std::size_t i = 0; i < n; i += len)
		{
			std::complex<double> wn (1.0);
			for (std::size_t k = 0; k < len / 2; ++k)
			{
				const std::complex<double> u = a[i + k], v = a[i + k + len / 2] * wn;
				a[i + k] = u + v;
				a[i + k + len / 2] = u - v;
				wn *= w;
			}
		}
	}
}

static void testDriveAliasing ()
{
	std::printf ("-- drive aliasing (4x + ADAA)\n");
	const double fs = 48000.0;
	const int N = 32768;
	const char* names[kNumCurves] = { "Soft", "Tube", "Hard", "Fold", "Rectify" };
	for (int curve = 0; curve < kNumCurves; ++curve)
	{
		for (int bin : { 4301, 6827 })   // odd bins: ~6.3 and ~10 kHz
		{
			const double f0 = bin * fs / N;
			Dsp dsp;
			dsp.setSampleRate (fs);
			setPlain (dsp, kDrive, 18.0);
			setPlain (dsp, kBias, 15.0);
			setPlain (dsp, kCurve, curve);
			dsp.snapToTargets ();
			Stereo in;
			in.l.resize (static_cast<std::size_t> (2 * N));
			for (int i = 0; i < 2 * N; ++i)
				in.l[static_cast<std::size_t> (i)] = static_cast<float> (0.5 * std::sin (2.0 * 3.141592653589793 * f0 * i / fs));
			in.r = in.l;
			const Stereo out = run (dsp, in);
			CHECK (allFinite (out), "%s drive: non-finite output", names[curve]);

			std::vector<std::complex<double>> X (static_cast<std::size_t> (N));
			for (int i = 0; i < N; ++i)
				X[static_cast<std::size_t> (i)] = out.l[static_cast<std::size_t> (N + i)]
				    * (0.5 - 0.5 * std::cos (2.0 * 3.141592653589793 * i / N));
			fftInPlace (X);
			double harmonic = 0.0, alias = 0.0;
			for (int k = 8; k < N / 2; ++k)
			{
				const double f = k * fs / N;
				const double m = std::abs (X[static_cast<std::size_t> (k)]);
				if (std::fabs (f - std::round (f / f0) * f0) < 5.0 * fs / N)
					harmonic = std::max (harmonic, m);
				else if (f < 16000.0)
					alias = std::max (alias, m);
			}
			const double db = 20.0 * std::log10 (alias / std::max (1e-30, harmonic) + 1e-30);
			std::printf ("   %-8s %5.0f Hz: worst alias below 16 kHz %6.1f dB\n", names[curve], f0, db);
			CHECK (db < -40.0, "%s drive at %.0f Hz aliases %.1f dB re the loudest harmonic", names[curve], f0, db);
		}
	}

	// Switching Drive out fades over 5 ms: the oversampled path trails the
	// dry one by ~2.7 samples, so a cut would step. No sample-to-sample
	// move at the switch may exceed 1.5x the steady driven signal's own (a cut reads ~2.7x).
	{
		const int n = static_cast<int> (fs);
		const int half = (n / 2 / 256) * 256;   // on a block boundary
		Stereo in;
		in.l.resize (static_cast<std::size_t> (n));
		for (int i = 0; i < n; ++i)   // a zero crossing, the steepest point, at the switch
			in.l[static_cast<std::size_t> (i)] = static_cast<float> (0.25 * std::sin (2.0 * 3.141592653589793 * 1000.0 * (i - half) / fs));
		in.r = in.l;
		Dsp dsp;
		dsp.setSampleRate (fs);
		setPlain (dsp, kDrive, 6.0);
		dsp.snapToTargets ();
		Stereo out;
		out.l.assign (in.l.size (), 0.0f);
		out.r.assign (in.r.size (), 0.0f);
		for (int pos = 0; pos < n; pos += 256)
		{
			if (pos == half)
			{
				setPlain (dsp, kDrive, 0.0);
				dsp.snapToTargets ();   // the worst case: no parameter glide
			}
			const int m = std::min (256, n - pos);
			const float* ip[2] = { in.l.data () + pos, in.r.data () + pos };
			float* op[2] = { out.l.data () + pos, out.r.data () + pos };
			dsp.process (ip, 2, op, 2, m);
		}
		const auto step = [&] (int from, int to) {
			double w = 0.0;
			for (int i = from + 1; i < to; ++i)
				w = std::max (w, std::fabs (double (out.l[static_cast<std::size_t> (i)]) - out.l[static_cast<std::size_t> (i - 1)]));
			return w;
		};
		const double steady = step (half / 2, half), atSwitch = step (half - 1, half + static_cast<int> (0.02 * fs));
		std::printf ("   drive out: steady step %.4f, at the switch %.4f\n", steady, atSwitch);
		CHECK (atSwitch < 1.5 * steady, "switching drive out steps %.4f (steady %.4f)", atSwitch, steady);
		CHECK (identical (in, out, half + static_cast<int> (0.05 * fs)), "drive out: not bit-identical after the fade");
	}
}

//------------------------------------------------------------------------
// Clicks when settings change. 2026-11-29: switching presets mid-note
// clicked in 54 of 210 pairs (up to +24 dB); High Cut, Post High Cut and
// Codec Rate clicked going to and from Off (+4 to +20 dB); Echo Time
// crunched (+23 dB). A click here is the third difference's peak in the
// 300 ms after the change, over the larger of its peaks in each steady
// setting alone (both include their own noise and crackle).
//------------------------------------------------------------------------
static Stereo buzz (double fs, double seconds)
{
	// A 150 Hz buzz with 40 harmonics at 1/k: a voice's spectrum, steady.
	const int n = static_cast<int> (seconds * fs);
	std::vector<double> v (static_cast<std::size_t> (n));
	double peak = 0.0;
	for (int i = 0; i < n; ++i)
	{
		double x = 0.0;
		for (int k = 1; k <= 40; ++k)
			x += std::sin (2.0 * 3.141592653589793 * 150.0 * k * i / fs) / k;
		v[static_cast<std::size_t> (i)] = x;
		peak = std::max (peak, std::fabs (x));
	}
	Stereo s;
	s.l.resize (static_cast<std::size_t> (n));
	for (int i = 0; i < n; ++i)
		s.l[static_cast<std::size_t> (i)] = static_cast<float> (0.25 * v[static_cast<std::size_t> (i)] / peak);
	s.r = s.l;
	return s;
}

static double thirdDiffPeak (const Stereo& y, int from, int to)
{
	double m = 0.0;
	for (int i = std::max (from, 3); i < std::min (to, y.frames ()); ++i)
	{
		const std::size_t k = static_cast<std::size_t> (i);
		m = std::max (m, std::fabs (double (y.l[k]) - 3.0 * y.l[k - 1] + 3.0 * y.l[k - 2] - y.l[k - 3]));
	}
	return m;
}

/** Render `in` through an Engine on preset `a`, switching to `b` (if >= 0)
    at sample `at` (a multiple of `block`). */
static Stereo renderPresets (const Stereo& in, int a, int b, int at, int block, double fadeMs = 30.0)
{
	Engine e;
	e.setSampleRate (48000.0);
	e.setCrossfadeMs (fadeMs);
	double v[kNumParams];
	factoryPresetValues (a, v);
	e.changePreset (v);
	Stereo out;
	out.l.assign (in.l.size (), 0.0f);
	out.r.assign (in.r.size (), 0.0f);
	for (int pos = 0; pos < in.frames (); pos += block)
	{
		if (b >= 0 && pos == at)
		{
			factoryPresetValues (b, v);
			e.changePreset (v);
		}
		const int n = std::min (block, in.frames () - pos);
		const float* ip[2] = { in.l.data () + pos, in.r.data () + pos };
		float* op[2] = { out.l.data () + pos, out.r.data () + pos };
		e.process (ip, 2, op, 2, n);
	}
	return out;
}

static void testPresetCrossfade ()
{
	std::printf ("-- preset changes\n");
	const double fs = 48000.0;
	const Stereo in = buzz (fs, 3.0);
	const int at = static_cast<int> (1.5 * fs) / 256 * 256;
	const int count = factoryPresetCount ();
	std::vector<double> steady (static_cast<std::size_t> (count));
	for (int p = 0; p < count; ++p)
		steady[static_cast<std::size_t> (p)] = thirdDiffPeak (renderPresets (in, p, -1, 0, 256), static_cast<int> (0.5 * fs), in.frames ());

	// Each preset to the next, and to and from Clean: 42 switches.
	const auto worstOver = [&] (double fadeMs, const char*& wa, const char*& wb) {
		double worst = -300.0;
		for (int a = 0; a < count; ++a)
			for (int b : { (a + 1) % count, 0 })
			{
				if (a == b)
					continue;
				for (int dir = 0; dir < 2; ++dir)
				{
					const int x = dir ? b : a, y = dir ? a : b;
					const Stereo out = renderPresets (in, x, y, at, 256, fadeMs);
					const double ref = std::max (steady[static_cast<std::size_t> (x)], steady[static_cast<std::size_t> (y)]);
					const double db = 20.0 * std::log10 (thirdDiffPeak (out, at, at + static_cast<int> (0.3 * fs)) / ref);
					if (db > worst)
					{
						worst = db;
						wa = factoryPresetName (x);
						wb = factoryPresetName (y);
					}
				}
			}
		return worst;
	};
	const char *a = "", *b = "";
	const double faded = worstOver (30.0, a, b);
	std::printf ("   30 ms crossfade: worst %+.1f dB over steady (%s -> %s)\n", faded, a, b);
	CHECK (faded < 6.0, "preset change clicks %+.1f dB (%s -> %s)", faded, a, b);
	const double glided = worstOver (0.0, a, b);
	std::printf ("   plain glide (negative control): worst %+.1f dB (%s -> %s)\n", glided, a, b);
	CHECK (glided > 12.0, "negative control: the plain glide should click, read %+.1f dB", glided);

	// The same switch at the same sample, in other block sizes: identical.
	{
		const Stereo ref = renderPresets (in, 2, 12, at, 256);
		const Stereo small = renderPresets (in, 2, 12, at, 64);
		CHECK (identical (ref, small), "preset crossfade depends on the block size");
	}

	// A preset every 7 ms for a second: no runaway, no NaN.
	{
		Engine e;
		e.setSampleRate (fs);
		Stereo out;
		out.l.assign (in.l.size (), 0.0f);
		out.r.assign (in.r.size (), 0.0f);
		double v[kNumParams];
		int p = 0;
		for (int pos = 0; pos < in.frames (); pos += 336)
		{
			factoryPresetValues (p, v);
			e.changePreset (v);
			p = (p + 7) % count;
			const int n = std::min (336, in.frames () - pos);
			const float* ip[2] = { in.l.data () + pos, in.r.data () + pos };
			float* op[2] = { out.l.data () + pos, out.r.data () + pos };
			e.process (ip, 2, op, 2, n);
		}
		CHECK (allFinite (out), "rapid preset changes: non-finite output");
		CHECK (peakDb (out) < 6.0, "rapid preset changes: peak %.1f dBFS", peakDb (out));
	}
}

static void testOffEnds ()
{
	std::printf ("-- blocks switching at their Off end, and echo time\n");
	const double fs = 48000.0;
	const Stereo in = buzz (fs, 2.0);
	const int at = static_cast<int> (fs) / 256 * 256;
	struct Move { const char* name; ParamID id; double from, to; ParamID otherId; double other; };
	const Move moves[] = {
		{ "High Cut 3000 -> Off",      kHighCut,     3000.0,  20000.0, kInputGain, 0.0 },
		{ "High Cut Off -> 3000",      kHighCut,     20000.0, 3000.0,  kInputGain, 0.0 },
		{ "Post High Cut 3200 -> Off", kPostHighCut, 3200.0,  20000.0, kInputGain, 0.0 },
		{ "Post High Cut Off -> 3200", kPostHighCut, 20000.0, 3200.0,  kInputGain, 0.0 },
		{ "Low Cut 300 -> Off",        kLowCut,      300.0,   20.0,    kInputGain, 0.0 },
		{ "Codec Rate 8000 -> Off",    kCodecRate,   8000.0,  48000.0, kInputGain, 0.0 },
		{ "Codec Rate Off -> 8000",    kCodecRate,   48000.0, 8000.0,  kInputGain, 0.0 },
		{ "Echo Time 200 -> 100",      kEchoTime,    200.0,   100.0,   kEchoLevel, -6.0 },
		{ "Freq Shift 60 -> 0",        kFreqShift,   60.0,    0.0,     kInputGain, 0.0 },
		{ "Freq Shift 0 -> 60",        kFreqShift,   0.0,     60.0,    kInputGain, 0.0 },
		{ "Freq Shift 3 -> 0",         kFreqShift,   3.0,     0.0,     kInputGain, 0.0 },
		{ "Freq Shift 0 -> -3",        kFreqShift,   0.0,     -3.0,    kInputGain, 0.0 },
	};
	for (const Move& m : moves)
	{
		const auto render = [&] (double from, double to, bool change) {
			Dsp dsp;
			dsp.setSampleRate (fs);
			setPlain (dsp, m.otherId, m.other);
			setPlain (dsp, m.id, from);
			dsp.snapToTargets ();
			dsp.reset ();
			Stereo out;
			out.l.assign (in.l.size (), 0.0f);
			out.r.assign (in.r.size (), 0.0f);
			for (int pos = 0; pos < in.frames (); pos += 256)
			{
				if (change && pos == at)
					setPlain (dsp, m.id, to);
				const int n = std::min (256, in.frames () - pos);
				const float* ip[2] = { in.l.data () + pos, in.r.data () + pos };
				float* op[2] = { out.l.data () + pos, out.r.data () + pos };
				dsp.process (ip, 2, op, 2, n);
			}
			return out;
		};
		const double ref = std::max (thirdDiffPeak (render (m.from, m.from, false), static_cast<int> (0.5 * fs), in.frames ()),
		                             thirdDiffPeak (render (m.to, m.to, false), static_cast<int> (0.5 * fs), in.frames ()));
		const double db = 20.0 * std::log10 (thirdDiffPeak (render (m.from, m.to, true), at, at + static_cast<int> (0.3 * fs)) / ref);
		std::printf ("   %-26s %+5.1f dB over steady\n", m.name, db);
		CHECK (db < 3.0, "%s clicks %+.1f dB", m.name, db);
	}
}

/** Freq Shift automated through 0 Hz, as a host sends a knob turn: one
    value a block, landing on exactly 0 on the way. 0 Hz used to switch
    the shifter out, and its Hilbert pair is allpass chains, not a wire:
    a step at every arrival at 0 and every departure. */
static void testFreqShiftThroughZero ()
{
	std::printf ("-- Freq Shift swept through 0 Hz\n");
	const double fs = 48000.0;
	const Stereo in = buzz (fs, 3.0);
	const int block = 256;
	const auto render = [&] (const std::function<double (int)>& hz) {
		Dsp dsp;
		dsp.setSampleRate (fs);
		setPlain (dsp, kFreqShift, hz (0));
		dsp.snapToTargets ();
		dsp.reset ();
		Stereo out;
		out.l.assign (in.l.size (), 0.0f);
		out.r.assign (in.r.size (), 0.0f);
		for (int pos = 0; pos < in.frames (); pos += block)
		{
			setPlain (dsp, kFreqShift, hz (pos));
			const int n = std::min (block, in.frames () - pos);
			const float* ip[2] = { in.l.data () + pos, in.r.data () + pos };
			float* op[2] = { out.l.data () + pos, out.r.data () + pos };
			dsp.process (ip, 2, op, 2, n);
		}
		return out;
	};
	const int from = static_cast<int> (0.5 * fs);
	double ref = 0.0;
	for (double hz : { -20.0, -1.0, 0.0, 1.0, 20.0 })
		ref = std::max (ref, thirdDiffPeak (render ([=] (int) { return hz; }), from, in.frames ()));

	const int start = static_cast<int> (1.0 * fs) / block * block;
	struct Sweep { const char* name; std::function<double (int)> hz; };
	const Sweep sweeps[] = {
		// +20 to -20 Hz in 1 Hz steps, one a block: 0 for one block.
		{ "+20 -> -20, 1 Hz a block", [=] (int pos) {
			return std::max (-20.0, 20.0 - std::max (0, pos - start) / block); } },
		// Down to 0, a quarter second there, then back up.
		{ "+20 -> 0 -> +20", [=] (int pos) {
			const int k = std::max (0, pos - start) / block;
			return k < 20 ? 20.0 - k : (k < 67 ? 0.0 : std::min (20.0, double (k - 67))); } },
		// Wobbling across 0 a few times.
		{ "+-2 Hz across 0", [=] (int pos) {
			const int k = std::max (0, pos - start) / block;
			const double t[] = { 2.0, 1.0, 0.0, -1.0, -2.0, -1.0, 0.0, 1.0 };
			return t[k % 8]; } },
	};
	for (const Sweep& w : sweeps)
	{
		const Stereo out = render (w.hz);
		CHECK (allFinite (out), "%s: non-finite output", w.name);
		const double db = 20.0 * std::log10 (thirdDiffPeak (out, start, in.frames ()) / ref);
		std::printf ("   %-26s %+5.1f dB over steady\n", w.name, db);
		CHECK (db < 3.0, "Freq Shift %s clicks %+.1f dB", w.name, db);
	}

	// Parked at 0 Hz, the shifter is out again: the path is a wire.
	{
		const Stereo out = render ([=] (int pos) { return pos < start ? 20.0 : 0.0; });
		Dsp dsp;
		dsp.setSampleRate (fs);
		dsp.snapToTargets ();
		dsp.reset ();
		const Stereo dry = run (dsp, in, block);
		CHECK (identical (out, dry, static_cast<int> (2.0 * fs)), "Freq Shift back at 0 Hz is not bit-identical to Off");
	}
}

/** The megaphone's feedback howl. It must howl on loud words, stay under
    its -6 dBFS ceiling however hard it is pushed, die away once the voice
    stops, and leave the path bit-identical once it is back at Off. With
    every other block at its default the output is the input plus the
    ring, so the ring is out - in. */
static void testHowl ()
{
	std::printf ("-- feedback howl\n");
	const auto ringOf = [] (const Stereo& out, const Stereo& in) {
		Stereo r = out;
		for (std::size_t i = 0; i < r.l.size (); ++i)
		{
			r.l[i] -= in.l[i];
			r.r[i] -= in.r[i];
		}
		return r;
	};
	const auto render = [] (double fs, const Stereo& in, double howl, double pitch, double inGain,
	                        int offAt = -1) {
		Dsp dsp;
		dsp.setSampleRate (fs);
		setPlain (dsp, kHowl, howl);
		setPlain (dsp, kHowlPitch, pitch);
		setPlain (dsp, kInputGain, inGain);
		dsp.snapToTargets ();
		dsp.reset ();
		Stereo out;
		out.l.assign (in.l.size (), 0.0f);
		out.r.assign (in.r.size (), 0.0f);
		for (int pos = 0; pos < in.frames (); pos += 256)
		{
			if (pos == offAt)
				setPlain (dsp, kHowl, 0.0);
			const int n = std::min (256, in.frames () - pos);
			const float* ip[2] = { in.l.data () + pos, in.r.data () + pos };
			float* op[2] = { out.l.data () + pos, out.r.data () + pos };
			dsp.process (ip, 2, op, 2, n);
		}
		return out;
	};
	CHECK (kParams[kHowl].plainDefault == 0.0, "Howl must default to Off");
	for (int p = 0; p < factoryPresetCount (); ++p)
	{
		double v[kNumParams];
		factoryPresetValues (p, v);
		CHECK (v[kHowl] == kParams[kHowl].defaultNormalized (), "preset %s turns the howl on", factoryPresetName (p));
	}

	for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
	{
		// 2.4 s of voice, then 1 s of silence. The synthetic voice's RMS
		// for a -12 dBFS peak differs with the host rate (its pulses are
		// one sample wide), so Input Gain brings it to -24 dBFS RMS: the
		// howl rides on level, as a real one does.
		const Stereo in = voiceSignal (fs, 2.4, 1.0, true);
		const int voiceEnd = static_cast<int> (2.4 * fs);
		const double gain = -24.0 - rmsDb (in, 0, voiceEnd);
		const Stereo dry = render (fs, in, 0.0, 1000.0, gain);
		for (double pitch : { 500.0, 1500.0, 4000.0 })
		{
			const Stereo ring = ringOf (render (fs, in, 100.0, pitch, gain), dry);
			const double howlDb = rmsDb (ring, 0, voiceEnd) - rmsDb (dry, 0, voiceEnd);
			const double ringPeak = peakDb (ring);
			const double tail = peakDb (ring, voiceEnd + static_cast<int> (0.5 * fs));
			if (fs == 48000.0)
				std::printf ("   %4.0f Hz at 100 %%: ring %+5.1f dB on the voice, peak %5.1f dBFS, %6.1f dBFS 0.5 s after\n",
				             pitch, howlDb, ringPeak, tail);
			CHECK (allFinite (ring), "howl at %.0f Hz, %.0f: not finite", pitch, fs);
			CHECK (ringPeak > -12.0, "howl at %.0f Hz, %.0f: rings only to %.1f dBFS - no howl", pitch, fs, ringPeak);
			CHECK (ringPeak <= -6.0 + 0.01, "howl at %.0f Hz, %.0f: peak %.2f dBFS over the ceiling", pitch, fs, ringPeak);
			CHECK (tail < -80.0, "howl at %.0f Hz, %.0f: still %.1f dBFS 0.5 s after the voice", pitch, fs, tail);
		}
	}

	const double fs = 48000.0;
	const Stereo in = voiceSignal (fs, 2.4, 1.0);
	const int voiceEnd = static_cast<int> (2.4 * fs);

	// Driven 24 dB into it: still under the ceiling, still dies away.
	{
		const Stereo hot = render (fs, in, 100.0, 1000.0, 24.0);
		const Stereo dry = render (fs, in, 0.0, 1000.0, 24.0);
		const Stereo ring = ringOf (hot, dry);
		CHECK (allFinite (hot), "hot howl: not finite");
		CHECK (peakDb (ring) <= -6.0 + 0.01, "hot howl peaks %.2f dBFS", peakDb (ring));
		CHECK (peakDb (ring, voiceEnd + static_cast<int> (0.5 * fs)) < -80.0, "hot howl does not die away");
	}

	// Low settings colour loud words without taking off: the ring stays
	// well under the voice.
	{
		const Stereo ring = ringOf (render (fs, in, 25.0, 1500.0, 0.0), in);
		const double db = rmsDb (ring, 0, voiceEnd) - rmsDb (in, 0, voiceEnd);
		std::printf ("   1500 Hz at 25 %%: ring %+5.1f dB on the voice\n", db);
		CHECK (db < -6.0, "Howl 25 %% already howls (%+.1f dB)", db);
	}

	// Silence in, Howl full: nothing comes out of nothing.
	{
		Stereo quiet = in;
		std::fill (quiet.l.begin (), quiet.l.end (), 0.0f);
		std::fill (quiet.r.begin (), quiet.r.end (), 0.0f);
		CHECK (peakDb (render (fs, quiet, 100.0, 1500.0, 24.0)) < -200.0, "howl from silence");
	}

	// Turned to Off in the middle of a howl: it goes, and the path is
	// bit-identical to Off once it has.
	{
		const int offAt = static_cast<int> (1.2 * fs) / 256 * 256;
		const Stereo out = render (fs, in, 100.0, 1500.0, 0.0, offAt);
		CHECK (allFinite (out), "howl turned off: not finite");
		CHECK (identical (out, in, offAt + static_cast<int> (0.5 * fs)), "Howl back at Off is not bit-identical");
	}
}

//------------------------------------------------------------------------
// The speaker impulse response: reading files, the session form, the
// convolver against a direct sum, its normalisation at every rate, and
// the IR in the chain - switched in, swapped, and on the response screen.
//------------------------------------------------------------------------
static std::string bundledIr (const char* name)
{
#ifdef VP_SOURCE_DIR
	const std::string root = VP_SOURCE_DIR;
#else
	const std::string root = ".";
#endif
	return root + "/resource/speaker-irs/" + name + ".wav";
}

static void testSpeakerIr ()
{
	std::printf ("-- speaker IR\n");
	using Bytes = std::vector<std::uint8_t>;
	const auto le = [] (Bytes& v, std::uint32_t x, int n) { for (int i = 0; i < n; ++i) v.push_back (std::uint8_t (x >> (8 * i))); };
	const auto be = [] (Bytes& v, std::uint32_t x, int n) { for (int i = n - 1; i >= 0; --i) v.push_back (std::uint8_t (x >> (8 * i))); };
	const auto tag = [] (Bytes& v, const char* t) { v.insert (v.end (), t, t + 4); };

	// A 16-bit and a 24-bit PCM WAV, three channels (two kept).
	for (int bits : { 16, 24 })
	{
		const int ch = 3, frames = 100, bps = bits / 8;
		Bytes v;
		tag (v, "RIFF"); le (v, 36 + frames * ch * bps, 4); tag (v, "WAVE");
		tag (v, "LIST"); le (v, 3, 4); v.insert (v.end (), { 1, 2, 3, 0 });   // an odd chunk, padded
		tag (v, "fmt "); le (v, 16, 4); le (v, 1, 2); le (v, ch, 2); le (v, 44100, 4); le (v, 44100 * ch * bps, 4);
		le (v, ch * bps, 2); le (v, bits, 2);
		tag (v, "data"); le (v, frames * ch * bps, 4);
		for (int f = 0; f < frames; ++f)
			for (int c = 0; c < ch; ++c)
			{
				const double x = (c == 0 ? 0.5 : -0.25) * (f == 0 ? 1.0 : 0.1);
				le (v, static_cast<std::uint32_t> (static_cast<std::int32_t> (std::lround (x * std::ldexp (1.0, bits - 1)))), bps);
			}
		IrSource ir;
		std::string err;
		CHECK (parseIrFile (v, ir, err), "%d-bit WAV: %s", bits, err.c_str ());
		CHECK (ir.channels == 2 && ir.frames () == frames && ir.rate == 44100.0, "%d-bit WAV read %d ch %d frames %.0f Hz",
		       bits, ir.channels, ir.frames (), ir.rate);
		CHECK (! ir.samples.empty () && near (ir.samples[0], 0.5, 1e-4) && near (ir.samples[1], -0.25, 1e-4),
		       "%d-bit WAV samples wrong", bits);
	}

	// A 16-bit AIFF and a float AIFC at 96 kHz.
	for (int fl = 0; fl < 2; ++fl)
	{
		const int frames = 64, bps = fl ? 4 : 2;
		Bytes v;
		tag (v, "FORM"); be (v, 0, 4); tag (v, fl ? "AIFC" : "AIFF");
		tag (v, "COMM"); be (v, fl ? 22 : 18, 4); be (v, 1, 2); be (v, frames, 4); be (v, fl ? 32 : 16, 2);
		// 96000 as an 80-bit extended: exponent 16383 + 16, mantissa 96000 << 47.
		be (v, 16383 + 16, 2); be (v, 0xBB800000u, 4); be (v, 0, 4);
		if (fl)
			tag (v, "fl32");
		tag (v, "SSND"); be (v, 8 + frames * bps, 4); be (v, 0, 4); be (v, 0, 4);
		for (int f = 0; f < frames; ++f)
		{
			const float x = f == 0 ? 0.75f : 0.0f;
			if (fl)
			{
				std::uint32_t u;
				std::memcpy (&u, &x, 4);
				be (v, u, 4);
			}
			else
				be (v, static_cast<std::uint32_t> (std::lround (x * 32768.0)), 2);
		}
		IrSource ir;
		std::string err;
		CHECK (parseIrFile (v, ir, err), "%s: %s", fl ? "AIFC" : "AIFF", err.c_str ());
		CHECK (ir.channels == 1 && ir.frames () == frames && near (ir.rate, 96000.0, 1e-6) && near (ir.samples[0], 0.75, 1e-4),
		       "%s read wrong: %d ch %d frames %.1f Hz", fl ? "AIFC" : "AIFF", ir.channels, ir.frames (), ir.rate);
	}

	// Refusals: not audio, silent, truncated. And the 0.5 s cut.
	{
		IrSource ir;
		std::string err;
		CHECK (! parseIrFile (Bytes (100, 7), ir, err), "garbage read as audio");
		IrSource silent;
		silent.channels = 1;
		silent.rate = 48000.0;
		silent.samples.assign (100, 0.0f);
		CHECK (! parseIrFile (wavFloatBytes (silent), ir, err), "a silent file was accepted");
		IrSource longOne = silent;
		longOne.samples.assign (48000, 0.1f);
		CHECK (parseIrFile (wavFloatBytes (longOne), ir, err) && ir.frames () == 24000, "a 1 s IR kept %d frames", ir.frames ());
		Bytes cut = wavFloatBytes (longOne);
		cut.resize (30);
		CHECK (! parseIrFile (cut, ir, err), "a truncated header was accepted");
	}

	// The session form round-trips, and refuses damage.
	{
		IrSource ir;
		ir.channels = 2;
		ir.rate = 44100.0;
		ir.name = "Test_IR-one";
		for (int i = 0; i < 200; ++i)
			ir.samples.push_back (static_cast<float> (std::sin (i * 0.1)));
		const Bytes bytes = serialiseIr (ir);
		IrSource back;
		CHECK (deserialiseIr (bytes.data (), bytes.size (), back), "session form does not read back");
		CHECK (back.channels == 2 && back.rate == 44100.0 && back.name == ir.name && back.samples == ir.samples,
		       "session form changed the IR");
		CHECK (irDisplayName (back) == "TEST IR ONE", "display name '%s'", irDisplayName (back).c_str ());
		CHECK (! deserialiseIr (bytes.data (), bytes.size () - 1, back) && back.empty (), "a short session IR was accepted");
		CHECK (serialiseIr (IrSource ()).empty (), "no IR should serialise to nothing");
	}

	// The convolver is the direct sum, from the first sample (no latency),
	// at every length either side of its partition edges.
	{
		Random rng (77);
		double worst = 0.0;
		for (int len : { 1, 63, 64, 65, 1023, 1024, 1025, 2049, 24000 })
		{
			IrSource ir;
			ir.channels = 1;
			ir.rate = 48000.0;
			for (int i = 0; i < len; ++i)
				ir.samples.push_back (static_cast<float> (rng.bipolar () * std::exp (-4.0 * i / len)));
			ir.samples[0] = 1.0f;
			IrKernel k;
			k.build (ir, 48000.0);
			IrConvolver cv;
			cv.allocate (48000.0);
			const auto& h = k.taps (0);
			std::vector<double> x (5000);
			for (double& s : x)
				s = rng.bipolar ();
			for (int n = 0; n < static_cast<int> (x.size ()); ++n)
			{
				double d = 0.0;
				for (int i = 0; i < static_cast<int> (h.size ()) && i <= n; ++i)
					d += h[static_cast<std::size_t> (i)] * x[static_cast<std::size_t> (n - i)];
				worst = std::max (worst, std::fabs (cv.process (k, 0, x[static_cast<std::size_t> (n)]) - d));
			}
		}
		std::printf ("   convolver against the direct sum: worst error %.1e\n", worst);
		CHECK (worst < 1e-9, "convolver differs from the direct sum by %.2e", worst);
	}

	// The same IR at any host rate has the same response, at 0 dB over
	// the voice band.
	{
		IrSource radio;
		std::string err;
		CHECK (readIrFile (bundledIr ("Transistor Radio"), radio, err), "bundled Transistor Radio: %s", err.c_str ());
		IrSource horn;
		CHECK (readIrFile (bundledIr ("PA Horn"), horn, err), "bundled PA Horn: %s", err.c_str ());
		CHECK (radio.name == "Transistor Radio" && horn.name == "PA Horn", "bundled IR names");
		double spread = 0.0;
		for (double f : { 300.0, 1000.0, 2600.0, 4000.0 })
		{
			double lo = 1e9, hi = -1e9;
			for (double fs : { 44100.0, 48000.0, 96000.0, 192000.0 })
			{
				IrKernel k;
				k.build (radio, fs);
				std::complex<double> h (0.0, 0.0);
				const auto& t = k.taps (0);
				for (std::size_t n = 0; n < t.size (); ++n)
					h += t[n] * std::polar (1.0, -kTwoPi * f * n / fs);
				const double db = 20.0 * std::log10 (std::abs (h));
				lo = std::min (lo, db);
				hi = std::max (hi, db);
			}
			spread = std::max (spread, hi - lo);
		}
		std::printf ("   Transistor Radio at 44.1-192 kHz: response within %.2f dB\n", spread);
		CHECK (spread < 0.3, "the IR's response differs by %.2f dB across host rates", spread);
	}

	// In the chain: a unit impulse as the IR is a wire, so the speaker at
	// 100 % with it passes the input.
	const double fs = 48000.0;
	{
		IrSource dirac;
		dirac.channels = 1;
		dirac.rate = fs;
		dirac.samples = { 1.0f };
		IrKernel k;
		k.build (dirac, fs);
		Dsp dsp;
		dsp.setSampleRate (fs);
		setPlain (dsp, kSpeakerAmount, 100);
		setPlain (dsp, kSpeakerType, kSpeakerIr);
		dsp.setIr (&k);
		dsp.snapToTargets ();
		dsp.reset ();
		const Stereo in = noiseSignal (fs, 0.5);
		const Stereo out = run (dsp, in);
		double worst = 0.0;
		for (std::size_t i = 0; i < in.l.size (); ++i)
			worst = std::max (worst, std::fabs (double (out.l[i]) - in.l[i]));
		CHECK (worst < 1e-6, "a unit-impulse IR is not a wire: off by %.2e", worst);
	}

	// Switching Model <-> IR, and swapping one IR for another, mid-note:
	// no click over the steady settings.
	{
		IrSource radio, horn;
		std::string err;
		readIrFile (bundledIr ("Transistor Radio"), radio, err);
		readIrFile (bundledIr ("PA Horn"), horn, err);
		IrKernel kr, kh;
		kr.build (radio, fs);
		kh.build (horn, fs);
		const Stereo in = buzz (fs, 2.0);
		const int at = static_cast<int> (fs) / 256 * 256;
		// type: 0 model, 1 IR; kernel a before `at`, b after.
		const auto render = [&] (int typeA, int typeB, const IrKernel* a, const IrKernel* b) {
			Dsp dsp;
			dsp.setSampleRate (fs);
			setPlain (dsp, kSpeakerAmount, 100);
			setPlain (dsp, kSpeakerSize, 8);
			setPlain (dsp, kSpeakerType, typeA);
			dsp.setIr (a);
			dsp.snapToTargets ();
			dsp.reset ();
			Stereo out;
			out.l.assign (in.l.size (), 0.0f);
			out.r.assign (in.r.size (), 0.0f);
			for (int pos = 0; pos < in.frames (); pos += 256)
			{
				if (pos == at)
				{
					setPlain (dsp, kSpeakerType, typeB);
					dsp.setIr (b);
				}
				const int n = std::min (256, in.frames () - pos);
				const float* ip[2] = { in.l.data () + pos, in.r.data () + pos };
				float* op[2] = { out.l.data () + pos, out.r.data () + pos };
				dsp.process (ip, 2, op, 2, n);
			}
			return out;
		};
		const int from = static_cast<int> (0.5 * fs);
		const double model = thirdDiffPeak (render (0, 0, &kr, &kr), from, in.frames ());
		const double radioSteady = thirdDiffPeak (render (1, 1, &kr, &kr), from, in.frames ());
		const double hornSteady = thirdDiffPeak (render (1, 1, &kh, &kh), from, in.frames ());
		struct Move { const char* name; int a, b; const IrKernel *ka, *kb; double ref; };
		const Move moves[] = {
			{ "Model -> IR",           0, 1, &kr, &kr, std::max (model, radioSteady) },
			{ "IR -> Model",           1, 0, &kr, &kr, std::max (model, radioSteady) },
			{ "IR swapped while heard", 1, 1, &kr, &kh, std::max (model, std::max (radioSteady, hornSteady)) },
		};
		for (const Move& m : moves)
		{
			const Stereo out = render (m.a, m.b, m.ka, m.kb);
			const double db = 20.0 * std::log10 (thirdDiffPeak (out, at, at + static_cast<int> (0.3 * fs)) / m.ref);
			std::printf ("   %-24s %+5.1f dB over steady\n", m.name, db);
			CHECK (allFinite (out), "%s: not finite", m.name);
			CHECK (db < 3.0, "speaker %s clicks %+.1f dB", m.name, db);
		}

		// A kernel built at another rate is ignored: the model plays.
		{
			IrKernel wrong;
			wrong.build (radio, 96000.0);
			const Stereo a = render (1, 1, &wrong, &wrong);
			const Stereo b = render (0, 0, &kr, &kr);
			CHECK (identical (a, b), "a kernel at the wrong rate was used");
		}

		// The response screen with the IR is the chain's.
		std::complex<double> resp[3];
		const double freqs[3] = { 700.0, 1500.0, 2600.0 };
		irResponse (radio, freqs, 3, resp);
		for (int i = 0; i < 3; ++i)
		{
			double p[kNumParams];
			Dsp d;
			d.setSampleRate (fs);
			setPlain (d, kSpeakerAmount, 100);
			setPlain (d, kSpeakerType, kSpeakerIr);
			d.setIr (&kr);
			d.snapToTargets ();
			d.reset ();
			for (ParamID id = 0; id < kNumParams; ++id)
				p[id] = d.parameter (id);
			double db = 0.0;
			chainResponse (p, fs, &freqs[i], 1, &db, &resp[i]);
			Stereo sine;
			const int n = static_cast<int> (fs);
			sine.l.resize (static_cast<std::size_t> (n));
			for (int j = 0; j < n; ++j)
				sine.l[static_cast<std::size_t> (j)] = static_cast<float> (0.05 * std::sin (kTwoPi * freqs[i] * j / fs));
			sine.r = sine.l;
			const Stereo out = run (d, sine);
			const double measured = rmsDb (out, n / 2) - rmsDb (sine, n / 2);
			CHECK (std::fabs (measured - db) < 0.3, "IR screen says %.2f dB at %.0f Hz, the chain makes %.2f", db, freqs[i], measured);
		}
	}

	// The howl goes round through the speaker, model or IR: it still howls
	// at every pitch (an IR weak there is made up), stays bounded, and
	// dies once the voice stops - the loop is scaled by the speaker's
	// largest gain, horn comb included.
	{
		IrSource radio, horn;
		std::string err;
		readIrFile (bundledIr ("Transistor Radio"), radio, err);
		readIrFile (bundledIr ("PA Horn"), horn, err);
		IrKernel kr, kh;
		kr.build (radio, fs);
		kh.build (horn, fs);
		const Stereo in = voiceSignal (fs, 2.4, 1.0, true);
		const int voiceEnd = static_cast<int> (2.4 * fs);
		const double gain = -24.0 - rmsDb (in, 0, voiceEnd);
		struct Case { const char* name; int type; const IrKernel* k; double hornFb; };
		const Case cases[] = {
			{ "model",            kSpeakerModel, &kr, 0.0 },
			{ "model, horn 90 %", kSpeakerModel, &kr, 90.0 },
			{ "Transistor Radio", kSpeakerIr,    &kr, 0.0 },
			{ "PA Horn",          kSpeakerIr,    &kh, 0.0 },
			{ "PA Horn, horn 90 %", kSpeakerIr,  &kh, 90.0 },
		};
		for (const Case& cs : cases)
			for (double pitch : { 500.0, 1500.0, 3500.0 })
			{
				const auto render = [&] (double howl) {
					Dsp dsp;
					dsp.setSampleRate (fs);
					setPlain (dsp, kInputGain, gain);
					setPlain (dsp, kSpeakerAmount, 100);
					setPlain (dsp, kSpeakerSize, 8);
					setPlain (dsp, kSpeakerType, cs.type);
					setPlain (dsp, kHornLength, cs.hornFb > 0.0 ? 40.0 : 0.0);
					setPlain (dsp, kHornFeedback, cs.hornFb);
					setPlain (dsp, kHowl, howl);
					setPlain (dsp, kHowlPitch, pitch);
					dsp.setIr (cs.k);
					dsp.snapToTargets ();
					dsp.reset ();
					return run (dsp, in, 256);
				};
				const Stereo dry = render (0.0), wet = render (100.0);
				Stereo ring = wet;
				for (std::size_t i = 0; i < ring.l.size (); ++i)
				{
					ring.l[i] -= dry.l[i];
					ring.r[i] -= dry.r[i];
				}
				const double howlDb = rmsDb (ring, 0, voiceEnd) - rmsDb (dry, 0, voiceEnd);
				const double tail = peakDb (wet, voiceEnd + static_cast<int> (0.5 * fs));
				const double peak = peakDb (wet);
				if (pitch == 1500.0 || howlDb < 0.0)
					std::printf ("   howl through %-18s %4.0f Hz: ring %+5.1f dB on the voice, ring peak %5.1f dBFS, %6.1f dBFS 0.5 s after\n",
					             cs.name, pitch, howlDb, peakDb (ring), tail);
				CHECK (allFinite (wet), "howl through %s at %.0f Hz: not finite", cs.name, pitch);
				CHECK (howlDb > 0.0, "howl through %s at %.0f Hz: only %+.1f dB - no howl", cs.name, pitch, howlDb);
				CHECK (peak < 3.0, "howl through %s at %.0f Hz: output peaks %.1f dBFS", cs.name, pitch, peak);
				CHECK (peakDb (ring) < -2.0, "howl through %s at %.0f Hz: the howl itself peaks %.1f dBFS", cs.name, pitch, peakDb (ring));
				CHECK (tail < -80.0, "howl through %s at %.0f Hz: still %.1f dBFS 0.5 s after the voice", cs.name, pitch, tail);
			}
	}

	// The IR's screen and button sit in the SPEAKER, clear of its controls.
	{
		using namespace Layout;
		const Rect p = irPanel (), s = sectionRect (7);
		CHECK (p.left >= s.left && p.right <= s.right && p.top >= s.top && p.bottom <= s.bottom, "IR panel outside the SPEAKER");
		for (const Control& c : kControls)
		{
			const Rect o = controlRect (c);
			CHECK (! (p.left < o.right && o.left < p.right && p.top < o.bottom && o.top < p.bottom), "IR panel overlaps %s", c.label);
		}
	}
}

//------------------------------------------------------------------------
// The panel's layout: the only way to check it without opening a host.
//------------------------------------------------------------------------
static bool inside (const Layout::Box& b, const Layout::Rect& r)
{
	return b.left >= r.left && b.right <= r.right && b.top >= r.top && b.bottom <= r.bottom;
}

static void testLayout ()
{
	using namespace Layout;
	std::printf ("-- panel layout\n");
	std::printf ("   panel %d x %d\n", kEditorWidth, kEditorHeight);
	CHECK (rowWidth (0) == rowWidth (5), "the two rows differ: %d and %d", rowWidth (0), rowWidth (5));

	std::set<ParamID> seen;
	for (int i = 0; i < kNumControls; ++i)
	{
		const Control& c = kControls[i];
		CHECK (seen.insert (c.id).second, "%s twice on the panel", c.label);
		const Rect r = controlRect (c);
		const Rect s = sectionRect (c.section);
		CHECK (r.left >= s.left && r.right <= s.right && r.top >= s.top && r.bottom <= s.bottom,
		       "%s outside its section", c.label);
		if (c.section == 0)
			CHECK (c.row > 0, "%s under the response screen", c.label);
		for (int j = 0; j < i; ++j)
		{
			const Rect o = controlRect (kControls[j]);
			const bool overlap = r.left < o.right && o.left < r.right && r.top < o.bottom && o.top < r.bottom;
			CHECK (! overlap, "%s overlaps %s", c.label, kControls[j].label);
		}
		CHECK (Lettering::width (c.label, kTextLabel) <= r.width () - 2, "label %s too wide", c.label);

		if (c.kind == Kind::Knob)
		{
			// The widest reading over the whole travel must fit the cell.
			const ParamDef& d = paramDef (c.id);
			double widest = 0.0;
			std::string worst;
			for (int k = 0; k <= 200; ++k)
			{
				char buf[64];
				formatValue (d, k / 200.0, buf, sizeof buf);
				std::string text = buf;
				const bool word = d.offText != nullptr && text == d.offText;
				if (! word && d.units[0] != '\0')
					text += std::string (" ") + d.units;
				const double w = Lettering::width (text, kTextValue);
				if (w > widest)
				{
					widest = w;
					worst = text;
				}
			}
			CHECK (widest <= r.width () - 2, "%s reading '%s' is %.0f px in a %d px cell", c.label, worst.c_str (), widest, r.width ());
		}
		else
		{
			const Selector g = selectorOf (c);
			for (int k = 0; k < g.positions; ++k)
			{
				const std::string name = c.names ? c.names[k] : paramDef (c.id).names[k];
				const Box b = selectorLabelBox (g, k, name);
				CHECK (inside (b, s), "%s position '%s' leaves the section", c.label, name.c_str ());
				CHECK (b.left >= r.left - 22.0 && b.right <= r.right + 22.0, "%s position '%s' past the view's overhang", c.label, name.c_str ());
			}
		}
	}
	// Every parameter is on the panel.
	for (ParamID id = 0; id < kNumParams; ++id)
		CHECK (seen.count (id) == 1, "%s is not on the panel", kParams[id].title);
	CHECK (seen.count (kBypass) == 1, "bypass is not on the panel");

	// The response screen is the chain's own: a sine through the filters
	// alone comes out at the level the screen says.
	{
		Dsp dsp;
		const double fs = 48000.0;
		dsp.setSampleRate (fs);
		const PresetValue on[] = { { kLowCut, 300 }, { kLowCutSlope, kSlope24 }, { kHonkGain, 6 }, { kHonkFreq, 1500 },
		                           { kSpeakerAmount, 100 }, { kSpeakerSize, 6 }, { kSpeakerModes, 50 }, { kPostHighCut, 3000 } };
		for (const auto& pv : on)
			setPlain (dsp, pv.id, pv.plain);
		dsp.snapToTargets ();
		double internal[kNumParams];
		for (ParamID id = 0; id < kNumParams; ++id)
			internal[id] = dsp.parameter (id);
		for (double f : { 150.0, 700.0, 1500.0, 2500.0, 5000.0 })
		{
			double db = 0.0;
			chainResponse (internal, fs, &f, 1, &db);
			Dsp run1;
			run1.setSampleRate (fs);
			for (const auto& pv : on)
				setPlain (run1, pv.id, pv.plain);
			run1.reset ();
			Stereo in;
			const int n = static_cast<int> (fs);
			in.l.resize (static_cast<std::size_t> (n));
			for (int i = 0; i < n; ++i)
				in.l[static_cast<std::size_t> (i)] = static_cast<float> (0.1 * std::sin (kTwoPi * f * i / fs));
			in.r = in.l;
			const Stereo out = run (run1, in);
			const double measured = rmsDb (out, n / 2) - rmsDb (in, n / 2);
			CHECK (std::fabs (measured - db) < 0.2, "screen says %.2f dB at %.0f Hz, the chain makes %.2f", db, f, measured);
		}
	}
}

//------------------------------------------------------------------------
/** The modulator's carrier with Carrier Shape up: its square is summed
    from harmonics below Nyquist, so ring-modulating a tone leaves nothing
    but k fc +/- fm. Before (tanh of the sine, per sample) the worst alias
    was -22 dB with a 3 kHz carrier. */
static void testCarrierAliasing ()
{
	std::printf ("-- ring modulator carrier aliasing\n");
	const int N = 32768;
	for (double fs : { 44100.0, 48000.0 })
		for (double shape : { 0.0, 100.0 })
			for (int cbin : { 1101, 2229 })   // ~1.5 and ~3 kHz
			{
				const double fc = cbin * fs / N, fm = 147 * fs / N;
				Dsp dsp;
				dsp.setSampleRate (fs);
				setPlain (dsp, kCarrierFreq, fc);
				setPlain (dsp, kModDepth, 100);
				setPlain (dsp, kAmRing, 100);
				setPlain (dsp, kCarrierShape, shape);
				dsp.snapToTargets ();
				Stereo in;
				in.l.resize (static_cast<std::size_t> (2 * N));
				for (int i = 0; i < 2 * N; ++i)
					in.l[static_cast<std::size_t> (i)] = static_cast<float> (0.5 * std::sin (kTwoPi * fm * i / fs));
				in.r = in.l;
				const Stereo out = run (dsp, in);
				std::vector<std::complex<double>> X (static_cast<std::size_t> (N));
				for (int i = 0; i < N; ++i)
					X[static_cast<std::size_t> (i)] = out.l[static_cast<std::size_t> (N + i)] * (0.5 - 0.5 * std::cos (kTwoPi * i / N));
				fftInPlace (X);
				const double tol = 5.0 * fs / N;
				double wanted = 0.0, alias = 0.0;
				for (int k = 8; k < N / 2; ++k)
				{
					const double f = k * fs / N, m = std::abs (X[static_cast<std::size_t> (k)]);
					bool expected = false;
					for (int h = 1; h * fc < fs && ! expected; h += 2)
						expected = std::fabs (f - std::fabs (h * fc - fm)) < tol || std::fabs (f - (h * fc + fm)) < tol;
					if (expected)
						wanted = std::max (wanted, m);
					else if (f < 16000.0)
						alias = std::max (alias, m);
				}
				const double db = 20.0 * std::log10 (alias / std::max (1e-30, wanted) + 1e-30);
				std::printf ("   %5.0f Hz carrier at %5.0f, shape %3.0f %%: worst alias below 16 kHz %6.1f dB\n", fc, fs, shape, db);
				CHECK (db < -90.0, "ring carrier %.0f Hz, shape %.0f %%, aliases %.1f dB", fc, shape, db);
			}
}

//------------------------------------------------------------------------
/** Silence after signal, WITHOUT the processor's flush-to-zero guard (the
    tests never set it): every recursive path must flush itself (clean ()
    and bounded () in DspBlocks.h), so no output sample is ever subnormal
    and the silent tail costs no more than the signal did. Every preset,
    and a patch with every tail and loop on at once. */
static void testSilenceAfterSignal ()
{
	std::printf ("-- silence after signal (no FTZ)\n");
	const double fs = 44100.0;
	const Stereo in = voiceSignal (fs, 1.0, 20.0);
	const int last = static_cast<int> (20.0 * fs);
	IrSource horn;
	std::string err;
	CHECK (readIrFile (bundledIr ("PA Horn"), horn, err), "PA Horn: %s", err.c_str ());
	IrKernel kernel;
	kernel.build (horn, fs);
	for (int p = -1; p < factoryPresetCount (); ++p)
	{
		Dsp dsp;
		dsp.setSampleRate (fs);
		if (p >= 0)
			loadPreset (dsp, p);
		else
		{
			const PresetValue tails[] = {
				{ kLowCut, 300 }, { kHighCut, 3000 }, { kEchoTime, 300 }, { kEchoLevel, 0 }, { kEchoFeedback, 50 },
				{ kRoom, 100 }, { kHowl, 100 }, { kSpeakerAmount, 100 }, { kSpeakerType, kSpeakerIr },
				{ kHornLength, 100 }, { kHornFeedback, 90 }, { kVocoderAmount, 100 } };
			for (const auto& pv : tails)
				setPlain (dsp, pv.id, pv.plain);
			dsp.setIr (&kernel);
		}
		dsp.reset ();
		const Stereo out = run (dsp, in, 512);
		int subnormal = 0;
		double tail = 0.0;
		for (std::size_t i = 0; i < out.l.size (); ++i)
		{
			for (float v : { out.l[i], out.r[i] })
			{
				subnormal += std::fpclassify (v) == FP_SUBNORMAL;
				if (static_cast<int> (i) >= last)
					tail = std::max (tail, static_cast<double> (std::fabs (v)));
			}
		}
		const char* name = p < 0 ? "every tail and loop" : factoryPresetName (p);
		CHECK (subnormal == 0, "%s: %d subnormal output samples", name, subnormal);
		if (p < 0)
		{
			// No noise source is on here, so after 20 s it is silence.
			std::printf ("   every tail and loop: loudest sample in the last second %.1f dBFS\n",
			             20.0 * std::log10 (tail + 1e-300));
			CHECK (tail < 1e-15, "every tail and loop: still %.3g after 20 s of silence", tail);
		}
	}
}

//------------------------------------------------------------------------
static bool allDrawable (const std::string& s)
{
	for (uint32_t c : Lettering::codePoints (s))
		if (c != ' ' && Lettering::glyphFor (c) == nullptr)
			return false;
	return true;
}

/** The About box (AboutInfo.h, WornVinyl's): its button covers the
    wordmark and nothing else, and every row fits the box at its worst. */
static void testAboutBox ()
{
	using namespace Layout;
	using namespace About;
	std::printf ("-- the About box\n");

	// The wordmark's button: round VOCAL PROCESSOR, clear of the divider
	// (22 px past the wordmark), the header rule and every control.
	const Rect wm = wordmarkRect ();
	const double wmRight = kWordmarkLeft + Lettering::width ("VOCAL", kTextWordmark) + kWordmarkGap
	                       + Lettering::width ("PROCESSOR", kTextWordmark);
	const double wmCentre = kHeaderHeight / 2.0;
	CHECK (wm.left <= kWordmarkLeft && wm.right >= wmRight && wm.top <= wmCentre - kTextWordmark.height () / 2.0
	       && wm.bottom >= wmCentre + kTextWordmark.height () / 2.0, "the wordmark's button covers VOCAL PROCESSOR");
	CHECK (wm.right < wmRight + 22.0 && wm.bottom <= kHeaderHeight - 2 && wm.right < presetRect ().left - 60,
	       "the wordmark's button stays left of the divider and above the rule");
	for (const Control& c : kControls)
	{
		const Rect r = controlRect (c);
		CHECK (r.right <= wm.left || r.left >= wm.right || r.bottom <= wm.top || r.top >= wm.bottom,
		       "%s under the wordmark's button", c.label);
	}

	const std::string dev = "/Users/andy/DXi-DEv/VocalProcessor/build/VST3/Release/VocalProcessor.vst3";
	CHECK (bundlePath (dev + "/Contents/MacOS/VocalProcessor") == dev, "the VST3 bundle is found from its binary");
	CHECK (bundlePath ("/Library/Audio/Plug-Ins/Components/VocalProcessor.component/Contents/Resources/"
	                   "plugin.vst3/Contents/MacOS/VocalProcessor")
	           == "/Library/Audio/Plug-Ins/Components/VocalProcessor.component",
	       "under the AU wrapper the .component is what is named");
	const std::string win = "C:\\Program Files\\Common Files\\VST3\\VocalProcessor.vst3";
	CHECK (bundlePath (win + "\\Contents\\x86_64-win\\VocalProcessor.vst3") == win,
	       "on Windows the .vst3 folder is named, not the DLL inside it");
	CHECK (rateText (44100) == "44.1 kHz" && rateText (48000) == "48 kHz", "sample rates written as kHz");

	auto joined = [] (const std::vector<std::string>& v) { std::string j; for (auto& l : v) j += l; return j; };
	const auto wrapped = wrapPath (dev, kAboutValueW, 3);
	CHECK (joined (wrapped) == dev, "a wrapped path reads back whole");
	for (size_t i = 0; i + 1 < wrapped.size (); ++i)
		CHECK (wrapped[i].back () == '/', "a path line breaks after a '/'");
	std::string deep = "/Volumes/Projects";
	for (int i = 0; i < 20; ++i)
		deep += "/a-very-long-folder-name-" + std::to_string (i);
	deep += "/VocalProcessor.vst3";
	const auto cut = wrapPath (deep, kAboutValueW, kAboutPathLines);
	CHECK (static_cast<int> (cut.size ()) == kAboutPathLines && cut.front ().rfind ("...", 0) == 0,
	       "a very long path is cut to its lines, from the start");

	// Worst case: every row as long as it can reasonably get.
	Info info;
	info.version = "22.22.222.2222";
	info.commit = "abcdef0"; info.branch = "feature/a-rather-long-branch"; info.dirty = true;
	info.audio = { true, 192000.0, 8192, 64, 2, 2 };
	info.hostName = "Steinberg Cubase Pro 14.0.30";
	info.processName = "Cubase 14";
	info.binaryPath = deep + "/Contents/MacOS/VocalProcessor";
	const auto rs = rows (info);
	CHECK (rs.size () == 8, "the About box has its eight rows (%zu)", rs.size ());
	const double labelRoom = kAboutValueX - kAboutLabelX - 10.0;
	double widest = 0.0;
	for (const auto& r : rs)
	{
		CHECK (Lettering::width (r.label, kTextAboutLabel) <= labelRoom, "About label fits: %s", r.label.c_str ());
		CHECK (allDrawable (r.label), "About label drawable: %s", r.label.c_str ());
		for (const auto& l : r.lines)
		{
			widest = std::max (widest, textWidth (l));
			CHECK (textWidth (l) <= kAboutValueW, "About value fits: %s", l.c_str ());
		}
	}
	const double lastY = rowCentreY (rs, rs.size () - 1)
	                     + kAboutLineGap * static_cast<double> (rs.back ().lines.size () - 1);
	CHECK (lastY + 10.0 < kAboutFooterY - 16.0, "the About rows clear the footer (%.0f, rule at %.0f)", lastY,
	       kAboutFooterY - 16.0);
	const double boxW = kAboutBox.width () - 48.0;
	CHECK (textWidth (kAboutTagline) <= boxW && allDrawable (kAboutTagline), "the About tagline fits");
	CHECK (Lettering::width (kAboutFooter, kTextAboutNote) <= boxW && allDrawable (kAboutFooter), "the About footer fits");
	const double wmW = Lettering::width ("VOCAL", kTextWordmark) + kWordmarkGap + Lettering::width ("PROCESSOR", kTextWordmark);
	CHECK (wmW <= boxW && kAboutWordmarkY + kTextWordmark.height () / 2.0 < kAboutBox.top + 62.0,
	       "the wordmark fits the box's header band");
	CHECK (kAboutBox.left + kAboutBox.right == kEditorWidth && kAboutBox.top + kAboutBox.bottom == kEditorHeight,
	       "the About box is centred");
	std::printf ("   widest value %.0f of %.0f px; last row at %.0f, footer rule at %.0f\n", widest, kAboutValueW,
	             lastY, kAboutFooterY - 16.0);

	// NEGATIVE CONTROL: the same worst case in a box 200 px narrower must not fit.
	bool overflow = false;
	for (const auto& r : rows (info, kAboutValueW + 200.0))
		for (const auto& l : r.lines)
			overflow = overflow || textWidth (l) > kAboutValueW - 200.0;
	CHECK (overflow, "negative control: the worst case overflows a box 200 px narrower");

	// The Audio Unit wrapper names the app, not itself; not yet running.
	Info au;
	au.hostName = kAUWrapperHostName;
	au.processName = "Logic Pro";
	const auto ar = rows (au);
	CHECK (ar[2].lines[0].find ("Audio Unit") == 0 && ar[3].lines[0] == "Logic Pro" && ar[4].lines[0] == "not running yet",
	       "under the AU wrapper: format, host and audio rows");
}

//------------------------------------------------------------------------
// The panel's preset pick, by message (PresetHandoff.h). In Live the
// kProgram edit never arrives, so the message alone must apply the
// preset; in hosts that send both, the edit that follows must not apply
// it a second time - but automation and later picks still must.
//------------------------------------------------------------------------
static void testPresetHandoff ()
{
	PresetHandoff h;
	CHECK (h.take (48000) == -1, "nothing requested, nothing taken");

	// Live: the message only.
	h.request (3);
	CHECK (h.take (48000) == 3, "the pick is taken");
	CHECK (h.take (48000) == -1, "and only once");

	// Cubase-style: the edit for the same preset follows - an echo, once.
	h.advance (512);
	CHECK (h.isEcho (3), "the matching kProgram edit is an echo");
	CHECK (! h.isEcho (3), "a second edit is automation, not an echo");

	// An edit for another preset is never an echo.
	h.request (2);
	CHECK (h.take (48000) == 2, "second pick");
	CHECK (! h.isEcho (5), "a different preset applies");
	CHECK (! h.isEcho (2), "and ends the window");

	// Past the window, the same preset applies again.
	h.request (4);
	CHECK (h.take (1000) == 4, "third pick");
	h.advance (600);
	h.advance (600);
	CHECK (! h.isEcho (4), "an edit after the window is applied");

	// A pick that lands in the same block as its edit.
	h.request (1);
	CHECK (h.take (48000) == 1, "pick taken before the block's changes");
	CHECK (h.isEcho (1), "its edit in the same block is dropped");

	// Preset 0 is a pick like any other: -1 is the only "none".
	h.request (0);
	CHECK (h.take (48000) == 0, "preset 0 is a real pick, not 'none'");
}

//------------------------------------------------------------------------
int main ()
{
	testParamTable ();
	testPassThrough ();
	testBlocks ();
	testSmoothing ();
	testRobustness ();
	testLpc ();
	testSquelch ();
	testDropoutFill ();
	testDriveAliasing ();
	testOffEnds ();
	testFreqShiftThroughZero ();
	testHowl ();
	testSpeakerIr ();
	testPresetCrossfade ();
	testPresetHandoff ();
	testPresets ();
	testLayout ();
	testAboutBox ();
	testSilenceAfterSignal ();
	testCarrierAliasing ();
	std::printf ("\n%d checks, %d failures\n", gChecks, gFailures);
	return gFailures == 0 ? 0 : 1;
}
