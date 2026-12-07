//------------------------------------------------------------------------
// VocalProcessor - a preset picked on the panel, handed to the audio thread
//
// WHY (7 Dec 2026). The panel picks a preset by editing kProgram, the
// kIsProgramChange parameter, and the processor applies the preset when
// that edit arrives in process(). Ableton Live does not deliver it: the
// panel's knobs jumped to the preset (the controller draws them itself)
// while the processor stayed on the default patch, which is a
// bit-identical pass-through, so the VST3 sounded bypassed. The AU and
// every other host tested passed the edit on.
//
// So the controller ALSO sends the choice as a private message (Ableton's
// own advice for preset recall: ableton.github.io/plugins), the
// processor's notify() puts it here on the UI thread, and process() takes
// it at its next block. Hosts that do deliver the kProgram edit as well
// would then apply the same preset twice, so the edit that follows a
// message for the same preset, within about a second, is an ECHO and is
// dropped. Anything else - automation, another preset, the same preset
// after the second is up - is applied as before.
//
// SDK-free so the tests can hold it. Lock-free: one atomic int.
//------------------------------------------------------------------------

#pragma once

#include <atomic>

namespace VocalProcessor {

class PresetHandoff
{
public:
	/** UI thread: the panel picked this preset. */
	void request (int index) { mPending.store (index); }

	/** Audio thread, once per block before the parameter changes: the
	    preset to apply now, or -1. echoWindowFrames is how long a
	    matching kProgram edit counts as an echo of it. */
	int take (int echoWindowFrames)
	{
		const int index = mPending.exchange (-1);
		if (index >= 0)
		{
			mEcho = index;
			mEchoFramesLeft = echoWindowFrames;
		}
		return index;
	}

	/** Audio thread: a kProgram edit for this preset arrived. True if it
	    only repeats what take() has just applied, so should be dropped.
	    Any kProgram edit ends the window: one echo per message. */
	bool isEcho (int index)
	{
		const bool echo = mEcho >= 0 && index == mEcho;
		mEcho = -1;
		mEchoFramesLeft = 0;
		return echo;
	}

	/** Audio thread, once per block with audio, after the changes. */
	void advance (int frames)
	{
		if (mEcho < 0)
			return;
		mEchoFramesLeft -= frames;
		if (mEchoFramesLeft <= 0)
			mEcho = -1;
	}

private:
	std::atomic<int> mPending { -1 };
	int mEcho = -1;            // audio thread only
	int mEchoFramesLeft = 0;   // audio thread only
};

} // namespace VocalProcessor
