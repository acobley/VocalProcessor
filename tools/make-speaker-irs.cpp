// Makes the bundled speaker impulse responses in resource/speaker-irs/.
// They are modelled, not measured: an impulse through the filters below,
// 48 kHz mono 32-bit float, faded out over their last 10 ms.
//
//   c++ -std=c++17 -O2 -Isource tools/make-speaker-irs.cpp source/SpeakerIr.cpp \
//       -o /tmp/make-speaker-irs && /tmp/make-speaker-irs resource/speaker-irs
#include "DspBlocks.h"
#include "SpeakerIr.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace VocalProcessor;

namespace {

constexpr double kFs = 48000.0;

struct Peak { double f, q, db; };

IrSource render (const char* name, double seconds, double highHz, double highQ, double lowHz,
                 const std::vector<Peak>& peaks, double echoMs, double echoGain)
{
	const int n = static_cast<int> (seconds * kFs);
	Biquad hp1, hp2, lp1, lp2;
	hp1.setHighPass (kFs, highHz, highQ);
	hp2.setHighPass (kFs, highHz, 0.7071);
	lp1.setLowPass (kFs, lowHz, 0.5412);
	lp2.setLowPass (kFs, lowHz, 1.3066);
	std::vector<Biquad> pk (peaks.size ());
	for (std::size_t i = 0; i < peaks.size (); ++i)
		pk[i].setPeak (kFs, peaks[i].f, peaks[i].q, peaks[i].db);

	std::vector<double> y (static_cast<std::size_t> (n), 0.0);
	for (int i = 0; i < n; ++i)
	{
		double s = (i == 0) ? 1.0 : 0.0;
		s = hp2.process (hp1.process (s));
		for (auto& p : pk)
			s = p.process (s);
		y[static_cast<std::size_t> (i)] = lp2.process (lp1.process (s));
	}
	// A reflection inside the case or horn: a comb on the response.
	if (echoGain != 0.0)
	{
		const int d = static_cast<int> (echoMs * 0.001 * kFs);
		for (int i = n - 1; i >= d; --i)
			y[static_cast<std::size_t> (i)] += echoGain * y[static_cast<std::size_t> (i - d)];
	}
	const int fade = static_cast<int> (0.010 * kFs);
	double peak = 0.0;
	for (int i = 0; i < n; ++i)
	{
		if (i > n - fade)
			y[static_cast<std::size_t> (i)] *= 0.5 + 0.5 * std::cos (kPi * (i - (n - fade)) / fade);
		peak = std::max (peak, std::fabs (y[static_cast<std::size_t> (i)]));
	}
	IrSource ir;
	ir.channels = 1;
	ir.rate = kFs;
	ir.name = name;
	ir.samples.resize (static_cast<std::size_t> (n));
	for (int i = 0; i < n; ++i)
		ir.samples[static_cast<std::size_t> (i)] = static_cast<float> (0.5 * y[static_cast<std::size_t> (i)] / peak);
	return ir;
}

} // namespace

int main (int argc, char** argv)
{
	const std::string dir = argc > 1 ? argv[1] : ".";
	// A 6 cm speaker in a thin plastic case: no bass below its 380 Hz
	// cone resonance, a boxy hump at 900 Hz, cone break-up at 2.6 and
	// 4.1 kHz, nothing above 5.5 kHz.
	const IrSource radio = render ("Transistor Radio", 0.08, 380.0, 1.6, 5500.0,
	                               { { 900.0, 2.5, 5.0 }, { 2600.0, 4.0, 7.0 }, { 4100.0, 5.0, 4.0 }, { 1700.0, 6.0, -4.0 } },
	                               0.9, 0.25);
	// A re-entrant PA horn: its flare cuts off hard at 500 Hz, strong
	// throat resonances at 1.2 and 2.3 kHz, a dip where the folds cancel,
	// and the return from the mouth 2.4 ms later.
	const IrSource horn = render ("PA Horn", 0.12, 500.0, 2.2, 6000.0,
	                              { { 1200.0, 3.0, 8.0 }, { 2300.0, 4.0, 6.0 }, { 3400.0, 5.0, -6.0 }, { 750.0, 2.0, 3.0 } },
	                              2.4, -0.35);
	bool ok = true;
	for (const IrSource* ir : { &radio, &horn })
	{
		const std::string path = dir + "/" + ir->name + ".wav";
		ok = writeWavFloat (path, *ir) && ok;
		std::printf ("%s: %d samples\n", path.c_str (), ir->frames ());
	}
	return ok ? 0 : 1;
}
