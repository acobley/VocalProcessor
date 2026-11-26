// Loads the installed AU (aufx VoPr AECo), renders a test tone through
// every factory preset chosen the way an AU host chooses one
// (kAudioUnitProperty_PresentPreset), and prints the output level and the
// value the host now sees for two parameters. Proves the wrapper's preset
// index reaches the processor (the sound) and the controller (the knobs).
//
//   c++ -std=c++17 tools/au-preset-check.cpp -framework AudioToolbox \
//       -framework CoreFoundation -o /tmp/au-preset-check && /tmp/au-preset-check
#include <AudioToolbox/AudioToolbox.h>
#include <cmath>
#include <cstdio>
#include <vector>

static double gPhase = 0.0;
static OSStatus render (void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32,
                        UInt32 frames, AudioBufferList* io)
{
	for (UInt32 i = 0; i < frames; ++i)
	{
		// A buzzy 150 Hz "voice" at -12 dBFS.
		const double s = 0.25 * std::tanh (3.0 * std::sin (gPhase));
		gPhase += 2.0 * M_PI * 150.0 / 48000.0;
		for (UInt32 b = 0; b < io->mNumberBuffers; ++b)
			static_cast<float*> (io->mBuffers[b].mData)[i] = static_cast<float> (s);
	}
	return noErr;
}

int main ()
{
	AudioComponentDescription d = { kAudioUnitType_Effect, 'VoPr', 'AECo', 0, 0 };
	AudioComponent comp = AudioComponentFindNext (nullptr, &d);
	if (! comp) { std::printf ("AU not found\n"); return 1; }
	AudioUnit au = nullptr;
	if (AudioComponentInstanceNew (comp, &au) != noErr) { std::printf ("instantiate failed\n"); return 1; }

	AudioStreamBasicDescription f = {};
	f.mSampleRate = 48000; f.mFormatID = kAudioFormatLinearPCM;
	f.mFormatFlags = kAudioFormatFlagsNativeFloatPacked | kAudioFormatFlagIsNonInterleaved;
	f.mBytesPerPacket = 4; f.mFramesPerPacket = 1; f.mBytesPerFrame = 4; f.mChannelsPerFrame = 2; f.mBitsPerChannel = 32;
	AudioUnitSetProperty (au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &f, sizeof f);
	AudioUnitSetProperty (au, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 0, &f, sizeof f);
	AURenderCallbackStruct cb = { render, nullptr };
	AudioUnitSetProperty (au, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof cb);
	if (AudioUnitInitialize (au) != noErr) { std::printf ("initialize failed\n"); return 1; }

	CFArrayRef presets = nullptr;
	UInt32 size = sizeof presets;
	AudioUnitGetProperty (au, kAudioUnitProperty_FactoryPresets, kAudioUnitScope_Global, 0, &presets, &size);
	const CFIndex n = presets ? CFArrayGetCount (presets) : 0;
	std::printf ("%ld factory presets\n", (long) n);

	const UInt32 frames = 512;
	std::vector<float> l (frames), r (frames);
	int failures = 0;
	for (CFIndex p = 0; p < n; ++p)
	{
		const AUPreset* preset = static_cast<const AUPreset*> (CFArrayGetValueAtIndex (presets, p));
		AUPreset chosen = *preset;
		AudioUnitSetProperty (au, kAudioUnitProperty_PresentPreset, kAudioUnitScope_Global, 0, &chosen, sizeof chosen);
		AudioUnitReset (au, kAudioUnitScope_Global, 0);

		double peak = 0.0;
		AudioTimeStamp ts = {}; ts.mFlags = kAudioTimeStampSampleTimeValid;
		for (int block = 0; block < 94; ++block)   // ~1 s
		{
			struct { AudioBufferList list; AudioBuffer second; } abl;
			abl.list.mNumberBuffers = 2;
			abl.list.mBuffers[0] = { 1, frames * 4, l.data () };
			abl.second = { 1, frames * 4, r.data () };
			AudioUnitRenderActionFlags flags = 0;
			if (AudioUnitRender (au, &flags, &ts, 0, frames, &abl.list) != noErr) { std::printf ("render failed\n"); return 1; }
			ts.mSampleTime += frames;
			if (block > 20)
				for (UInt32 i = 0; i < frames; ++i)
					peak = std::fmax (peak, std::fabs (l[i]));
		}
		AudioUnitParameterValue lowCut = 0, width = 0;
		AudioUnitGetParameter (au, 1, kAudioUnitScope_Global, 0, &lowCut);
		AudioUnitGetParameter (au, 59, kAudioUnitScope_Global, 0, &width);
		char name[64] = {};
		CFStringGetCString (preset->presetName, name, sizeof name, kCFStringEncodingUTF8);
		std::printf ("  %2ld %-24s peak %6.1f dBFS   Low Cut param %.3f   Width param %.3f\n",
		             (long) p, name, 20.0 * std::log10 (peak + 1e-12), lowCut, width);
		if (p == 0 && std::fabs (20.0 * std::log10 (peak) + 12.0) > 0.1) ++failures;     // Clean is unity
		if (p == 1 && lowCut < 0.5) ++failures;                                          // Telephone: 300 Hz low cut
	}
	std::printf (failures ? "FAILED\n" : "OK\n");
	AudioUnitUninitialize (au);
	AudioComponentInstanceDispose (au);
	return failures ? 1 : 0;
}
