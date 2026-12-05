//------------------------------------------------------------------------
// VocalProcessor - the speaker impulse-response loader
//------------------------------------------------------------------------

#include "SpeakerIr.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>

namespace VocalProcessor {

namespace {

constexpr double kPiIr = 3.14159265358979323846;
constexpr int kMagPoints = 256;                   // IrKernel::magnitudeAt's table
constexpr double kMagLow = 40.0, kMagHigh = 20000.0;

/** The longest kernel, in taps, at rate fs - the convolver is sized by it
    and the kernel is cut to it, so the two always agree. */
int maxTaps (double fs)
{
	return static_cast<int> (kMaxIrSeconds * fs) + 64;
}

//------------------------------------------------------------------------
// Byte readers
//------------------------------------------------------------------------
struct Bytes
{
	const std::uint8_t* p;
	std::size_t n;

	bool has (std::size_t at, std::size_t len) const { return at <= n && len <= n - at; }
	std::uint32_t le32 (std::size_t at) const
	{
		return std::uint32_t (p[at]) | (std::uint32_t (p[at + 1]) << 8) | (std::uint32_t (p[at + 2]) << 16)
		       | (std::uint32_t (p[at + 3]) << 24);
	}
	std::uint16_t le16 (std::size_t at) const { return std::uint16_t (p[at] | (p[at + 1] << 8)); }
	std::uint32_t be32 (std::size_t at) const
	{
		return (std::uint32_t (p[at]) << 24) | (std::uint32_t (p[at + 1]) << 16) | (std::uint32_t (p[at + 2]) << 8)
		       | std::uint32_t (p[at + 3]);
	}
	std::uint16_t be16 (std::size_t at) const { return std::uint16_t ((p[at] << 8) | p[at + 1]); }
	bool tag (std::size_t at, const char* t) const { return has (at, 4) && std::memcmp (p + at, t, 4) == 0; }
};

/** One sample, as a double in -1..1. `bits` 8 is unsigned (WAV only). */
double pcm (const std::uint8_t* s, int bytes, bool bigEndian, bool isFloat, bool unsigned8)
{
	std::uint8_t b[8];
	for (int i = 0; i < bytes; ++i)
		b[i] = bigEndian ? s[bytes - 1 - i] : s[i];   // now little-endian
	if (isFloat)
	{
		if (bytes == 4)
		{
			float f;
			std::uint32_t u = std::uint32_t (b[0]) | (std::uint32_t (b[1]) << 8) | (std::uint32_t (b[2]) << 16)
			                  | (std::uint32_t (b[3]) << 24);
			std::memcpy (&f, &u, 4);
			return f;
		}
		std::uint64_t u = 0;
		for (int i = 7; i >= 0; --i)
			u = (u << 8) | b[i];
		double d;
		std::memcpy (&d, &u, 8);
		return d;
	}
	if (bytes == 1)
		return unsigned8 ? (b[0] - 128) / 128.0 : static_cast<std::int8_t> (b[0]) / 128.0;
	std::int64_t v = 0;
	for (int i = bytes - 1; i >= 0; --i)
		v = (v << 8) | b[i];
	const int shift = 64 - 8 * bytes;
	v = static_cast<std::int64_t> (static_cast<std::uint64_t> (v) << shift) >> shift;   // sign-extend
	return static_cast<double> (v) / std::ldexp (1.0, 8 * bytes - 1);
}

/** The 80-bit IEEE extended an AIFF stores its rate in. */
double extended80 (const std::uint8_t* e)
{
	const int expon = ((e[0] & 0x7F) << 8) | e[1];
	std::uint64_t mant = 0;
	for (int i = 2; i < 10; ++i)
		mant = (mant << 8) | e[i];
	if (expon == 0 && mant == 0)
		return 0.0;
	const double v = std::ldexp (static_cast<double> (mant), expon - 16383 - 63);
	return (e[0] & 0x80) ? -v : v;
}

bool fill (IrSource& out, const Bytes& b, std::size_t at, std::size_t avail, int channels, double rate,
           int bytesPerSample, bool bigEndian, bool isFloat, bool unsigned8, std::string& error)
{
	if (channels < 1 || rate < 1000.0 || rate > 768000.0 || bytesPerSample < 1 || bytesPerSample > 8)
	{
		error = "unsupported format";
		return false;
	}
	const std::size_t frameBytes = static_cast<std::size_t> (channels) * bytesPerSample;
	std::size_t frames = avail / frameBytes;
	frames = std::min (frames, static_cast<std::size_t> (kMaxIrSeconds * rate));
	if (frames == 0)
	{
		error = "no audio in the file";
		return false;
	}
	const int keep = std::min (channels, 2);
	out.channels = keep;
	out.rate = rate;
	out.samples.assign (frames * static_cast<std::size_t> (keep), 0.0f);
	double peak = 0.0;
	for (std::size_t f = 0; f < frames; ++f)
		for (int c = 0; c < keep; ++c)
		{
			const double v = pcm (b.p + at + f * frameBytes + static_cast<std::size_t> (c) * bytesPerSample,
			                      bytesPerSample, bigEndian, isFloat, unsigned8);
			const double clean = std::isfinite (v) ? v : 0.0;
			out.samples[f * static_cast<std::size_t> (keep) + static_cast<std::size_t> (c)] = static_cast<float> (clean);
			peak = std::max (peak, std::fabs (clean));
		}
	if (peak < 1e-9)
	{
		error = "the file is silent";
		out = IrSource ();
		return false;
	}
	return true;
}

bool parseWav (const Bytes& b, IrSource& out, std::string& error)
{
	int format = 0, channels = 0, bits = 0;
	double rate = 0.0;
	bool haveFmt = false;
	std::size_t at = 12;
	while (b.has (at, 8))
	{
		const std::size_t size = b.le32 (at + 4);
		const std::size_t body = at + 8;
		if (b.tag (at, "fmt ") && b.has (body, 16))
		{
			format = b.le16 (body);
			channels = b.le16 (body + 2);
			rate = b.le32 (body + 4);
			bits = b.le16 (body + 14);
			if (format == 0xFFFE && size >= 40 && b.has (body, 26))
				format = b.le16 (body + 24);   // the sub-format GUID's first two bytes
			haveFmt = true;
		}
		else if (b.tag (at, "data"))
		{
			if (! haveFmt)
				break;
			if (format != 1 && format != 3)
			{
				error = "compressed WAV is not supported";
				return false;
			}
			if (bits % 8 != 0)
			{
				error = "unsupported bit depth";
				return false;
			}
			const std::size_t avail = std::min (size, b.n - std::min (b.n, body));
			return fill (out, b, body, avail, channels, rate, bits / 8, false, format == 3, bits == 8, error);
		}
		at = body + size + (size & 1);
	}
	error = "not a WAV file with audio";
	return false;
}

bool parseAiff (const Bytes& b, IrSource& out, std::string& error)
{
	const bool aifc = b.tag (8, "AIFC");
	int channels = 0, bits = 0;
	double rate = 0.0;
	bool haveComm = false, isFloat = false, little = false;
	std::size_t at = 12;
	while (b.has (at, 8))
	{
		const std::size_t size = b.be32 (at + 4);
		const std::size_t body = at + 8;
		if (b.tag (at, "COMM") && b.has (body, 18))
		{
			channels = b.be16 (body);
			bits = b.be16 (body + 6);
			rate = extended80 (b.p + body + 8);
			if (aifc && b.has (body, 22))
			{
				if (b.tag (body + 18, "fl32") || b.tag (body + 18, "FL32"))
				{
					isFloat = true;
					bits = 32;
				}
				else if (b.tag (body + 18, "fl64") || b.tag (body + 18, "FL64"))
				{
					isFloat = true;
					bits = 64;
				}
				else if (b.tag (body + 18, "sowt"))
					little = true;
				else if (! b.tag (body + 18, "NONE") && ! b.tag (body + 18, "twos"))
				{
					error = "compressed AIFF is not supported";
					return false;
				}
			}
			haveComm = true;
		}
		else if (b.tag (at, "SSND") && b.has (body, 8))
		{
			if (! haveComm)
				break;
			const std::size_t offset = b.be32 (body);
			const std::size_t start = body + 8 + offset;
			const std::size_t end = std::min (b.n, body + size);
			if (start >= end)
				break;
			const int bytes = (bits + 7) / 8;
			return fill (out, b, start, end - start, channels, rate, bytes, ! little, isFloat, false, error);
		}
		at = body + size + (size & 1);
	}
	error = "not an AIFF file with audio";
	return false;
}

/** The response of `taps` (interleaved, `channels`) at `fs`, at f Hz. */
std::complex<double> responseAt (const float* taps, int frames, int channels, int c, double fs, double f)
{
	std::complex<double> h (0.0, 0.0);
	const double w = 2.0 * kPiIr * f / fs;
	const std::complex<double> step (std::cos (w), -std::sin (w));
	std::complex<double> e (1.0, 0.0);
	for (int n = 0; n < frames; ++n)
	{
		h += static_cast<double> (taps[static_cast<std::size_t> (n) * channels + c]) * e;
		e *= step;
		if ((n & 255) == 255)
			e /= std::abs (e);   // keep the rotator on the unit circle
	}
	return h;
}

/** The voice band's mean power gain over channels: what normalises. */
double voiceBandPower (const float* taps, int frames, int channels, double fs)
{
	constexpr int kPoints = 64;
	const double top = std::min (8000.0, 0.45 * fs);
	double sum = 0.0;
	for (int c = 0; c < channels; ++c)
		for (int i = 0; i < kPoints; ++i)
		{
			const double f = 100.0 * std::pow (top / 100.0, i / double (kPoints - 1));
			sum += std::norm (responseAt (taps, frames, channels, c, fs, f));
		}
	return sum / (kPoints * channels);
}

} // namespace

//------------------------------------------------------------------------
// Files
//------------------------------------------------------------------------
bool parseIrFile (const std::vector<std::uint8_t>& bytes, IrSource& out, std::string& error)
{
	out = IrSource ();
	const Bytes b { bytes.data (), bytes.size () };
	if (b.tag (0, "RIFF") && b.tag (8, "WAVE"))
		return parseWav (b, out, error);
	if (b.tag (0, "FORM") && (b.tag (8, "AIFF") || b.tag (8, "AIFC")))
		return parseAiff (b, out, error);
	error = "not a WAV or AIFF file";
	return false;
}

bool readIrFile (const std::string& path, IrSource& out, std::string& error)
{
	std::ifstream f (path, std::ios::binary);
	if (! f)
	{
		error = "cannot open the file";
		return false;
	}
	std::vector<std::uint8_t> bytes ((std::istreambuf_iterator<char> (f)), std::istreambuf_iterator<char> ());
	if (! parseIrFile (bytes, out, error))
		return false;
	std::string name = path;
	const std::size_t slash = name.find_last_of ("/\\");
	if (slash != std::string::npos)
		name = name.substr (slash + 1);
	const std::size_t dot = name.find_last_of ('.');
	if (dot != std::string::npos && dot > 0)
		name = name.substr (0, dot);
	out.name = name.substr (0, 64);
	return true;
}

std::vector<std::uint8_t> wavFloatBytes (const IrSource& ir)
{
	std::vector<std::uint8_t> v;
	const auto put32 = [&v] (std::uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back (std::uint8_t (x >> (8 * i))); };
	const auto put16 = [&v] (std::uint16_t x) { v.push_back (std::uint8_t (x)); v.push_back (std::uint8_t (x >> 8)); };
	const auto tag = [&v] (const char* t) { v.insert (v.end (), t, t + 4); };
	const std::uint32_t dataBytes = static_cast<std::uint32_t> (ir.samples.size () * 4);
	tag ("RIFF");
	put32 (36 + dataBytes);
	tag ("WAVE");
	tag ("fmt ");
	put32 (16);
	put16 (3);
	put16 (static_cast<std::uint16_t> (ir.channels));
	put32 (static_cast<std::uint32_t> (ir.rate));
	put32 (static_cast<std::uint32_t> (ir.rate) * 4u * static_cast<std::uint32_t> (ir.channels));
	put16 (static_cast<std::uint16_t> (4 * ir.channels));
	put16 (32);
	tag ("data");
	put32 (dataBytes);
	for (float s : ir.samples)
	{
		std::uint32_t u;
		std::memcpy (&u, &s, 4);
		put32 (u);
	}
	return v;
}

bool writeWavFloat (const std::string& path, const IrSource& ir)
{
	const std::vector<std::uint8_t> v = wavFloatBytes (ir);
	std::ofstream f (path, std::ios::binary);
	f.write (reinterpret_cast<const char*> (v.data ()), static_cast<std::streamsize> (v.size ()));
	return static_cast<bool> (f);
}

//------------------------------------------------------------------------
// The session form:
//   char[4] "VPIR", int32 version (1), int32 channels, int32 frames,
//   float64 rate, int32 name bytes, name (UTF-8), float32 samples[]
// all little-endian.
//------------------------------------------------------------------------
std::vector<std::uint8_t> serialiseIr (const IrSource& ir)
{
	std::vector<std::uint8_t> v;
	if (ir.empty ())
		return v;
	const auto put32 = [&v] (std::uint32_t x) { for (int i = 0; i < 4; ++i) v.push_back (std::uint8_t (x >> (8 * i))); };
	v.insert (v.end (), { 'V', 'P', 'I', 'R' });
	put32 (1);
	put32 (static_cast<std::uint32_t> (ir.channels));
	put32 (static_cast<std::uint32_t> (ir.frames ()));
	std::uint64_t r;
	std::memcpy (&r, &ir.rate, 8);
	put32 (static_cast<std::uint32_t> (r));
	put32 (static_cast<std::uint32_t> (r >> 32));
	put32 (static_cast<std::uint32_t> (ir.name.size ()));
	v.insert (v.end (), ir.name.begin (), ir.name.end ());
	for (float s : ir.samples)
	{
		std::uint32_t u;
		std::memcpy (&u, &s, 4);
		put32 (u);
	}
	return v;
}

bool deserialiseIr (const std::uint8_t* data, std::size_t size, IrSource& out)
{
	out = IrSource ();
	const Bytes b { data, size };
	if (data == nullptr || ! b.tag (0, "VPIR") || ! b.has (4, 24) || b.le32 (4) != 1)
		return false;
	const std::uint32_t channels = b.le32 (8), frames = b.le32 (12);
	const std::uint64_t r = std::uint64_t (b.le32 (16)) | (std::uint64_t (b.le32 (20)) << 32);
	double rate;
	std::memcpy (&rate, &r, 8);
	const std::uint32_t nameLen = b.le32 (24);
	if (channels < 1 || channels > 2 || ! std::isfinite (rate) || rate < 1000.0 || rate > 768000.0
	    || frames < 1 || frames > static_cast<std::uint32_t> (kMaxIrSeconds * rate) + 1 || nameLen > 256)
		return false;
	const std::size_t at = 28 + nameLen;
	const std::size_t count = std::size_t (frames) * channels;
	if (! b.has (28, nameLen) || ! b.has (at, count * 4))
		return false;
	IrSource ir;
	ir.channels = static_cast<int> (channels);
	ir.rate = rate;
	ir.name.assign (reinterpret_cast<const char*> (data + 28), nameLen);
	ir.samples.resize (count);
	for (std::size_t i = 0; i < count; ++i)
	{
		const std::uint32_t u = b.le32 (at + 4 * i);
		float f;
		std::memcpy (&f, &u, 4);
		ir.samples[i] = std::isfinite (f) ? f : 0.0f;
	}
	out = std::move (ir);
	return true;
}

std::string irDisplayName (const IrSource& ir)
{
	std::string s;
	for (char ch : ir.name)
	{
		if (ch == '_' || ch == '-')
			ch = ' ';
		if (ch >= 'a' && ch <= 'z')
			ch = static_cast<char> (ch - 'a' + 'A');
		if (static_cast<unsigned char> (ch) < 32 || static_cast<unsigned char> (ch) > 126)
			continue;
		if (ch == ' ' && (s.empty () || s.back () == ' '))
			continue;
		s += ch;
	}
	while (! s.empty () && s.back () == ' ')
		s.pop_back ();
	return s;
}

void irResponse (const IrSource& ir, const double* freqs, int count, std::complex<double>* out)
{
	if (ir.empty ())
	{
		for (int i = 0; i < count; ++i)
			out[i] = 1.0;
		return;
	}
	const int frames = ir.frames ();
	const double power = voiceBandPower (ir.samples.data (), frames, ir.channels, ir.rate);
	const double scale = power > 1e-24 ? 1.0 / std::sqrt (power) : 1.0;
	for (int i = 0; i < count; ++i)
	{
		double p = 0.0;
		std::complex<double> first;
		for (int c = 0; c < ir.channels; ++c)
		{
			const std::complex<double> h = freqs[i] < 0.5 * ir.rate
			                                   ? responseAt (ir.samples.data (), frames, ir.channels, c, ir.rate, freqs[i])
			                                   : std::complex<double> (0.0, 0.0);
			if (c == 0)
				first = h;
			p += std::norm (h);
		}
		// The averaged power's magnitude, the first channel's phase.
		const double mag = std::sqrt (p / ir.channels) * scale;
		const double a = std::abs (first);
		out[i] = (a > 0.0) ? first * (mag / a) : std::complex<double> (mag, 0.0);
	}
}

//------------------------------------------------------------------------
// FFT
//------------------------------------------------------------------------
void Fft::setSize (int n)
{
	mN = n;
	int bits = 0;
	while ((1 << bits) < n)
		++bits;
	mBitRev.resize (static_cast<std::size_t> (n));
	for (int i = 0; i < n; ++i)
	{
		int r = 0;
		for (int b = 0; b < bits; ++b)
			if (i & (1 << b))
				r |= 1 << (bits - 1 - b);
		mBitRev[static_cast<std::size_t> (i)] = r;
	}
	mTwiddle.resize (static_cast<std::size_t> (n / 2));
	for (int i = 0; i < n / 2; ++i)
		mTwiddle[static_cast<std::size_t> (i)] = std::polar (1.0, -2.0 * kPiIr * i / n);
}

void Fft::run (std::complex<double>* a, bool inverse) const
{
	const int n = mN;
	for (int i = 0; i < n; ++i)
	{
		const int j = mBitRev[static_cast<std::size_t> (i)];
		if (i < j)
			std::swap (a[i], a[j]);
	}
	for (int len = 2; len <= n; len <<= 1)
	{
		const int half = len >> 1, stride = n / len;
		for (int i = 0; i < n; i += len)
			for (int k = 0; k < half; ++k)
			{
				std::complex<double> w = mTwiddle[static_cast<std::size_t> (k * stride)];
				if (inverse)
					w = std::conj (w);
				const std::complex<double> t = w * a[i + k + half];
				a[i + k + half] = a[i + k] - t;
				a[i + k] += t;
			}
	}
}

//------------------------------------------------------------------------
// Kernel
//------------------------------------------------------------------------
void IrKernel::build (const IrSource& src, double fs)
{
	mFs = fs;
	mChannels = 0;
	mLength = 0;
	mFftSmall.setSize (2 * kSmall);
	mFftLarge.setSize (2 * kLarge);
	if (src.empty () || fs <= 0.0)
		return;

	const int channels = std::min (2, src.channels);
	const int inFrames = src.frames ();

	// Windowed-sinc resampling, band-limited below both Nyquists. The
	// samples of the band-limited continuous IR, not its response: the
	// voice-band normalisation below sets the level at any rate.
	std::vector<double> taps[2];
	if (std::fabs (src.rate - fs) < 1e-6)
	{
		for (int c = 0; c < channels; ++c)
		{
			taps[c].resize (static_cast<std::size_t> (inFrames));
			for (int n = 0; n < inFrames; ++n)
				taps[c][static_cast<std::size_t> (n)] = src.samples[static_cast<std::size_t> (n) * src.channels + c];
		}
	}
	else
	{
		constexpr double kZeroCrossings = 24.0;
		const double fc = 0.5 * std::min (src.rate, fs) * 0.95;
		const double halfWidth = kZeroCrossings / (2.0 * fc);   // seconds
		const int outFrames = static_cast<int> (std::ceil ((inFrames / src.rate + halfWidth) * fs));
		const double gain = 2.0 * fc / src.rate;
		for (int c = 0; c < channels; ++c)
		{
			taps[c].assign (static_cast<std::size_t> (outFrames), 0.0);
			for (int m = 0; m < outFrames; ++m)
			{
				const double t = m / fs;
				const int n0 = std::max (0, static_cast<int> (std::ceil ((t - halfWidth) * src.rate)));
				const int n1 = std::min (inFrames - 1, static_cast<int> (std::floor ((t + halfWidth) * src.rate)));
				double acc = 0.0;
				for (int n = n0; n <= n1; ++n)
				{
					const double d = t - n / src.rate;
					const double x = 2.0 * fc * d;
					const double sinc = (std::fabs (x) < 1e-12) ? 1.0 : std::sin (kPiIr * x) / (kPiIr * x);
					const double u = d / halfWidth;   // -1..1
					const double w = 0.42 + 0.5 * std::cos (kPiIr * u) + 0.08 * std::cos (2.0 * kPiIr * u);   // Blackman
					acc += src.samples[static_cast<std::size_t> (n) * src.channels + c] * sinc * w;
				}
				taps[c][static_cast<std::size_t> (m)] = acc * gain;
			}
		}
	}

	// Cut the silent end (under -100 dB of the peak) and anything past the
	// longest the convolver holds.
	double peak = 0.0;
	for (int c = 0; c < channels; ++c)
		for (double v : taps[c])
			peak = std::max (peak, std::fabs (v));
	int length = 0;
	for (int c = 0; c < channels; ++c)
		for (int n = static_cast<int> (taps[c].size ()) - 1; n >= length; --n)
			if (std::fabs (taps[c][static_cast<std::size_t> (n)]) > peak * 1e-5)
			{
				length = n + 1;
				break;
			}
	length = std::max (1, std::min (length, maxTaps (fs)));

	// 0 dB over the voice band.
	std::vector<float> inter (static_cast<std::size_t> (length) * channels);
	for (int c = 0; c < channels; ++c)
	{
		taps[c].resize (static_cast<std::size_t> (length), 0.0);
		for (int n = 0; n < length; ++n)
			inter[static_cast<std::size_t> (n) * channels + c] = static_cast<float> (taps[c][static_cast<std::size_t> (n)]);
	}
	const double power = voiceBandPower (inter.data (), length, channels, fs);
	const double scale = power > 1e-24 ? 1.0 / std::sqrt (power) : 1.0;

	mChannels = channels;
	mLength = length;
	mMagnitude.assign (kMagPoints, 0.0);
	for (int i = 0; i < kMagPoints; ++i)
	{
		const double f = kMagLow * std::pow (kMagHigh / kMagLow, i / double (kMagPoints - 1));
		double p = 0.0;
		if (f < 0.5 * fs)
			for (int c = 0; c < channels; ++c)
				p += std::norm (responseAt (inter.data (), length, channels, c, fs, f));
		mMagnitude[static_cast<std::size_t> (i)] = std::sqrt (p / channels) * scale;
	}
	for (int c = 0; c < channels; ++c)
	{
		mTaps[c] = taps[c];
		for (double& v : mTaps[c])
			v *= scale;

		// The partitioned levels: [64, 1024) in 64s and [1024, end) in 1024s.
		const int ends[2] = { std::min (length, kLarge), length };
		const int blocks[2] = { kSmall, kLarge };
		for (int l = 0; l < 2; ++l)
		{
			Level& lv = mLevel[c][l];
			const int B = blocks[l], start = B, end = ends[l];
			lv.block = B;
			lv.partitions = (end > start) ? (end - start + B - 1) / B : 0;
			lv.spectra.assign (static_cast<std::size_t> (lv.partitions) * 2 * B, std::complex<double> (0.0, 0.0));
			const Fft& fft = (l == 0) ? mFftSmall : mFftLarge;
			for (int k = 0; k < lv.partitions; ++k)
			{
				std::complex<double>* s = lv.spectra.data () + static_cast<std::size_t> (k) * 2 * B;
				for (int j = 0; j < B; ++j)
				{
					const int n = start + k * B + j;
					if (n < end)
						s[j] = mTaps[c][static_cast<std::size_t> (n)];
				}
				fft.forward (s);
			}
		}
	}
}

double IrKernel::magnitudeAt (double f) const
{
	if (mMagnitude.empty ())
		return 0.0;
	const double t = std::log (std::max (kMagLow, std::min (kMagHigh, f)) / kMagLow) / std::log (kMagHigh / kMagLow)
	                 * (kMagPoints - 1);
	const int i = std::min (kMagPoints - 2, static_cast<int> (t));
	const double u = t - i;
	return mMagnitude[static_cast<std::size_t> (i)] * (1.0 - u) + mMagnitude[static_cast<std::size_t> (i + 1)] * u;
}

//------------------------------------------------------------------------
// Convolver
//------------------------------------------------------------------------
void IrConvolver::allocate (double fs)
{
	mHistory.assign (IrKernel::kHead, 0.0);
	const int longest = maxTaps (fs);
	const int blocks[2] = { IrKernel::kSmall, IrKernel::kLarge };
	const int maxP[2] = { (IrKernel::kLarge - IrKernel::kSmall) / IrKernel::kSmall,
	                      std::max (0, (longest - IrKernel::kLarge + IrKernel::kLarge - 1) / IrKernel::kLarge) };
	for (int l = 0; l < 2; ++l)
	{
		Level& lv = mLevel[l];
		const int B = blocks[l];
		lv.block = B;
		lv.maxPartitions = maxP[l];
		lv.input.assign (static_cast<std::size_t> (2 * B), 0.0);
		lv.output.assign (static_cast<std::size_t> (B), 0.0);
		lv.fdl.assign (static_cast<std::size_t> (std::max (1, maxP[l])) * 2 * B, std::complex<double> (0.0, 0.0));
		lv.work.assign (static_cast<std::size_t> (2 * B), std::complex<double> (0.0, 0.0));
		lv.acc.assign (static_cast<std::size_t> (2 * B), std::complex<double> (0.0, 0.0));
	}
	reset ();
}

void IrConvolver::reset ()
{
	std::fill (mHistory.begin (), mHistory.end (), 0.0);
	mHistoryPos = 0;
	for (Level& lv : mLevel)
	{
		std::fill (lv.input.begin (), lv.input.end (), 0.0);
		std::fill (lv.output.begin (), lv.output.end (), 0.0);
		std::fill (lv.fdl.begin (), lv.fdl.end (), std::complex<double> (0.0, 0.0));
		lv.pos = 0;
		lv.slot = 0;
	}
}

double IrConvolver::runLevel (Level& lv, const IrKernel::Level& k, const Fft& fft, double x)
{
	const int P = std::min (k.partitions, lv.maxPartitions);
	if (P <= 0)
		return 0.0;
	const int B = lv.block, N = 2 * B;
	lv.input[static_cast<std::size_t> (B + lv.pos)] = x;
	const double y = lv.output[static_cast<std::size_t> (lv.pos)];
	if (++lv.pos == B)
	{
		lv.pos = 0;
		for (int i = 0; i < N; ++i)
			lv.work[static_cast<std::size_t> (i)] = lv.input[static_cast<std::size_t> (i)];
		fft.forward (lv.work.data ());
		std::complex<double>* slot = lv.fdl.data () + static_cast<std::size_t> (lv.slot) * N;
		std::copy (lv.work.begin (), lv.work.end (), slot);

		std::fill (lv.acc.begin (), lv.acc.end (), std::complex<double> (0.0, 0.0));
		for (int j = 0; j < P; ++j)
		{
			const int s = (lv.slot - j + P) % P;
			const std::complex<double>* X = lv.fdl.data () + static_cast<std::size_t> (s) * N;
			const std::complex<double>* H = k.spectra.data () + static_cast<std::size_t> (j) * N;
			for (int i = 0; i < N; ++i)
				lv.acc[static_cast<std::size_t> (i)] += H[i] * X[i];
		}
		fft.inverse (lv.acc.data ());
		const double inv = 1.0 / N;
		for (int i = 0; i < B; ++i)
			lv.output[static_cast<std::size_t> (i)] = lv.acc[static_cast<std::size_t> (B + i)].real () * inv;
		std::copy (lv.input.begin () + B, lv.input.end (), lv.input.begin ());
		lv.slot = (lv.slot + 1) % P;
	}
	return y;
}

double IrConvolver::process (const IrKernel& k, int channel, double x)
{
	if (k.empty () || mHistory.empty ())
		return 0.0;
	const int c = channel < k.mChannels ? channel : 0;
	const std::vector<double>& h = k.mTaps[c];

	mHistoryPos = (mHistoryPos + 1) & (IrKernel::kHead - 1);
	mHistory[static_cast<std::size_t> (mHistoryPos)] = x;
	const int head = std::min (IrKernel::kHead, k.mLength);
	double y = 0.0;
	for (int i = 0; i < head; ++i)
		y += h[static_cast<std::size_t> (i)] * mHistory[static_cast<std::size_t> ((mHistoryPos - i) & (IrKernel::kHead - 1))];
	y += runLevel (mLevel[0], k.mLevel[c][0], k.mFftSmall, x);
	y += runLevel (mLevel[1], k.mLevel[c][1], k.mFftLarge, x);
	return y;
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
