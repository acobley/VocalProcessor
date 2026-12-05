//------------------------------------------------------------------------
// VocalProcessor - the speaker impulse-response loader
//
// A speaker IR replaces the SPEAKER block's modelled cone and box (its
// rattle and horn still follow). Four pieces, all SDK-free so the tests
// reach every one:
//
//   IrSource     the IR as loaded: its own rate, mono or stereo, at most
//                kMaxIrSeconds, and a name for the panel. This is what
//                goes into the session (serialise / deserialise), so a
//                project sounds the same on another machine.
//   readIrFile   WAV (PCM 8-32 bit, float 32/64, extensible) and AIFF /
//                AIFC (PCM, 'sowt', fl32/fl64). Nothing else.
//   IrKernel     the IR at the host rate (windowed-sinc resampled),
//                normalised to 0 dB over the voice band, cut into
//                partitions and transformed. Immutable once built: built
//                off the audio thread, handed to it by pointer.
//   IrConvolver  one channel's running state. ZERO LATENCY: the first
//                64 taps are a direct FIR, taps 64-1023 run in 64-sample
//                FFT partitions and the rest in 1024-sample ones. Each
//                partitioned level's own block of delay is hidden by
//                starting it that many taps in. Allocated once, for the
//                longest IR at the host rate; never allocates afterwards.
//
// NORMALISATION. IRs come at any level. The kernel is scaled so its power
// gain averaged over 100 Hz - 8 kHz (log-spaced) is 0 dB - the voice band,
// and independent of the file's rate, so the same IR at 44.1 or 96 kHz
// sounds the same and Speaker Amount crossfades between like levels.
//------------------------------------------------------------------------

#pragma once

#include <complex>
#include <cstdint>
#include <string>
#include <vector>

namespace VocalProcessor {

constexpr double kMaxIrSeconds = 0.5;

//------------------------------------------------------------------------
struct IrSource
{
	int channels = 0;              // 0 = no IR loaded
	double rate = 0.0;
	std::vector<float> samples;    // interleaved, frames * channels
	std::string name;

	bool empty () const { return channels <= 0 || samples.empty (); }
	int frames () const { return channels > 0 ? static_cast<int> (samples.size ()) / channels : 0; }
};

/** Read a WAV or AIFF file. Longer than kMaxIrSeconds is cut there; more
    than two channels keeps the first two. `name` is the file's name
    without folder or extension. False, with `error`, on anything else. */
bool readIrFile (const std::string& path, IrSource& out, std::string& error);

/** The same, from bytes already in memory (the tests' way in). */
bool parseIrFile (const std::vector<std::uint8_t>& bytes, IrSource& out, std::string& error);

/** Write a mono or stereo 32-bit float WAV - for the bundled IRs and the
    tests. */
bool writeWavFloat (const std::string& path, const IrSource& ir);
std::vector<std::uint8_t> wavFloatBytes (const IrSource& ir);

/** The session form: little-endian, self-delimiting. deserialise refuses
    (and leaves `out` empty) on anything malformed or oversized. */
std::vector<std::uint8_t> serialiseIr (const IrSource& ir);
bool deserialiseIr (const std::uint8_t* data, std::size_t size, IrSource& out);

/** The panel's name for it: capitals, underscores and dashes as spaces. */
std::string irDisplayName (const IrSource& ir);

/** The IR's response at `freqs`, normalised as the kernel is - for the
    response screen. Channels averaged (power). */
void irResponse (const IrSource& ir, const double* freqs, int count, std::complex<double>* out);

//------------------------------------------------------------------------
/** A power-of-two complex FFT. */
class Fft
{
public:
	void setSize (int n);
	int size () const { return mN; }
	void forward (std::complex<double>* data) const { run (data, false); }
	/** Unscaled: divide by size() yourself. */
	void inverse (std::complex<double>* data) const { run (data, true); }

private:
	void run (std::complex<double>* data, bool inverse) const;
	int mN = 0;
	std::vector<int> mBitRev;
	std::vector<std::complex<double>> mTwiddle;
};

//------------------------------------------------------------------------
class IrKernel
{
public:
	static constexpr int kHead = 64;      // direct taps
	static constexpr int kSmall = 64;     // first partitioned level's block
	static constexpr int kLarge = 1024;   // second level's block

	/** Resample `src` to `fs`, normalise, partition. */
	void build (const IrSource& src, double fs);

	double sampleRate () const { return mFs; }
	int channels () const { return mChannels; }
	int length () const { return mLength; }
	bool empty () const { return mChannels <= 0; }

	/** Set by whoever hands kernels to the audio thread. */
	std::uint64_t generation = 0;

	/** The kernel's gain (channels' power averaged) at f Hz, from a table
	    made at build time - cheap enough for a control-rate step. */
	double magnitudeAt (double f) const;

	/** The resampled, normalised taps of channel c (for the tests). */
	const std::vector<double>& taps (int c) const { return mTaps[c < mChannels ? c : 0]; }

private:
	friend class IrConvolver;
	struct Level
	{
		int block = 0, partitions = 0;
		std::vector<std::complex<double>> spectra;   // partitions * 2 * block
	};

	double mFs = 0.0;
	int mChannels = 0, mLength = 0;
	std::vector<double> mTaps[2];
	std::vector<double> mMagnitude;   // at kMagPoints log-spaced, kMagLow..kMagHigh
	Level mLevel[2][2];   // [channel][small, large]
	Fft mFftSmall, mFftLarge;
};

//------------------------------------------------------------------------
class IrConvolver
{
public:
	/** Room for kMaxIrSeconds at `fs`. Allocates. */
	void allocate (double fs);
	void reset ();
	/** One sample through channel `channel` of `kernel`. The kernel must
	    have been built at the rate allocate() was given, and must stay the
	    same between resets. */
	double process (const IrKernel& kernel, int channel, double x);

private:
	struct Level
	{
		int block = 0, maxPartitions = 0;
		std::vector<double> input;                  // 2 * block: last block, this block
		std::vector<double> output;                 // block
		std::vector<std::complex<double>> fdl;      // maxPartitions * 2 * block
		std::vector<std::complex<double>> work, acc;
		int pos = 0, slot = 0;
	};
	double runLevel (Level& level, const IrKernel::Level& k, const Fft& fft, double x);

	std::vector<double> mHistory;   // kHead, circular
	int mHistoryPos = 0;
	Level mLevel[2];
};

//------------------------------------------------------------------------
} // namespace VocalProcessor
