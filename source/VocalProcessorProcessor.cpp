//------------------------------------------------------------------------
// VocalProcessor - audio processor implementation
//------------------------------------------------------------------------

#include "VocalProcessorProcessor.h"
#include "DenormalGuard.h"
#include "VocalProcessorIDs.h"
#include "VocalProcessorPresets.h"

#include "base/source/fstreamer.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"

#include <algorithm>
#include <cstring>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace VocalProcessor {

namespace {

//------------------------------------------------------------------------
// THE STATE STREAM, little-endian. The controller's setComponentState
// reads exactly this layout - change one, change both.
//
//   int32  version (1)
//   int32  count of values that follow (kNumParams when written)
//   double value[count]     normalised, in ParamID order
//   int32  bypass (0 or 1)
//   int32  factory preset index last chosen (display only)
//   int32  speaker IR bytes that follow (0 = none)      - added 5 Dec 2026
//   bytes  the speaker IR in its session form (serialiseIr, SpeakerIr.h)
//
// The IR is appended rather than versioned: an older build reads what it
// knows and ignores the rest, and a stream without it means no IR.
//
// A SHORT STREAM - one written by an older build with fewer parameters -
// leaves everything it does not mention at its DEFAULT. Not doing that is
// how loading an old project after a new one inherits the new one's
// settings. Ids are append-only, so an old stream's values are still the
// right parameters.
//------------------------------------------------------------------------
constexpr int32 kStateVersion = 1;

} // namespace

//------------------------------------------------------------------------
Processor::Processor ()
{
	setControllerClass (kControllerUID);

	// NO processContextRequirements.
	//
	// Since VST3 3.7 the ProcessContext is opt-in and the default is no
	// flags. Nothing in this chain is tempo-synced, so nothing is asked
	// for. If an LFO is ever synced to the host, add
	//     processContextRequirements.needTempo ();
	// here - without it the tempo silently reads 120 in every host, and
	// the validator prints "- None" rather than complaining.

	for (ParamID id = 0; id < kNumParams; ++id)
		mParams[id] = kParams[id].defaultNormalized ();
}

//------------------------------------------------------------------------
tresult PLUGIN_API Processor::initialize (FUnknown* context)
{
	const tresult result = AudioEffect::initialize (context);
	if (result != kResultOk)
		return result;

	addAudioInput (STR16 ("Stereo In"), SpeakerArr::kStereo);
	addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
	// No event input: this is an effect.
	return kResultOk;
}

//------------------------------------------------------------------------
void Processor::sendAudioSettings ()
{
	// setActive is UI-thread in VST3 and comes after setupProcessing and
	// setBusArrangements, so all of this is current.
	if (! getPeer ())
		return;
	if (IPtr<IMessage> message = owned (allocateMessage ()))
	{
		message->setMessageID (kAudioSettingsMessage);
		auto* attrs = message->getAttributes ();
		SpeakerArrangement arrangement = SpeakerArr::kStereo;
		getBusArrangement (kOutput, 0, arrangement);
		attrs->setFloat (kSampleRateAttribute, processSetup.sampleRate);
		attrs->setInt (kMaxBlockAttribute, processSetup.maxSamplesPerBlock);
		attrs->setInt (kSampleBitsAttribute, processSetup.symbolicSampleSize == kSample64 ? 64 : 32);
		attrs->setInt (kProcessModeAttribute, processSetup.processMode);
		attrs->setInt (kChannelsAttribute, SpeakerArr::getChannelCount (arrangement));
		sendMessage (message);
	}
}

//------------------------------------------------------------------------
tresult PLUGIN_API Processor::setActive (TBool state)
{
	if (state)
	{
		pushAllToDsp ();
		mDsp.reset ();
		sendAudioSettings ();
	}
	{
		std::lock_guard<std::mutex> lock (mIrMutex);
		mProcessing = state != 0;
		if (! mProcessing)
		{
			// No audio now: whatever was waiting goes in, and every older
			// kernel can go.
			if (IrKernel* k = mIrPending.exchange (nullptr))
				mDsp.setIr (k->empty () ? nullptr : k);
			mDsp.applyIrNow ();
			if (! mIrKernels.empty ())
				mIrAck = mIrKernels.back ()->generation;
			freeRetiredIr ();
		}
	}
	return AudioEffect::setActive (state);
}

//------------------------------------------------------------------------
tresult PLUGIN_API Processor::terminate ()
{
	{
		std::lock_guard<std::mutex> lock (mIrMutex);
		mIrPending = nullptr;
		mDsp.setIr (nullptr);
		mDsp.applyIrNow ();
		mIrKernels.clear ();
	}
	return AudioEffect::terminate ();
}

//------------------------------------------------------------------------
// The speaker IR. All of this runs off the audio thread.
//------------------------------------------------------------------------
void Processor::setIrSource (IrSource source)
{
	std::lock_guard<std::mutex> lock (mIrMutex);
	mIrSource = std::move (source);
	auto kernel = std::make_unique<IrKernel> ();
	kernel->build (mIrSource, mSampleRate);
	publishIr (std::move (kernel));
}

void Processor::rebuildIr ()
{
	std::lock_guard<std::mutex> lock (mIrMutex);
	auto kernel = std::make_unique<IrKernel> ();
	kernel->build (mIrSource, mSampleRate);
	publishIr (std::move (kernel));
}

/** Caller holds mIrMutex. */
void Processor::publishIr (std::unique_ptr<IrKernel> kernel)
{
	kernel->generation = ++mIrGeneration;
	IrKernel* raw = kernel.get ();
	mIrKernels.push_back (std::move (kernel));
	if (mProcessing)
		mIrPending.store (raw);
	else
	{
		mIrPending = nullptr;
		mDsp.setIr (raw->empty () ? nullptr : raw);
		mDsp.applyIrNow ();
		mIrAck = raw->generation;
	}
	freeRetiredIr ();
}

/** Caller holds mIrMutex. Everything older than what the audio thread
    has finished switching to is no longer referenced. */
void Processor::freeRetiredIr ()
{
	const std::uint64_t ack = mIrAck.load ();
	mIrKernels.erase (std::remove_if (mIrKernels.begin (), mIrKernels.end (),
	                                  [ack] (const std::unique_ptr<IrKernel>& k) { return k->generation < ack; }),
	                  mIrKernels.end ());
}

//------------------------------------------------------------------------
tresult PLUGIN_API Processor::setupProcessing (ProcessSetup& setup)
{
	mSampleRate = setup.sampleRate;
	mDsp.setSampleRate (mSampleRate);   // allocates; never on the audio thread
	rebuildIr ();                       // the IR at the new rate

	const std::size_t frames = static_cast<std::size_t> (std::max<int32> (setup.maxSamplesPerBlock, 1));
	for (int c = 0; c < 2; ++c)
	{
		mScratchIn[c].assign (frames, 0.0f);
		mScratchOut[c].assign (frames, 0.0f);
	}
	return AudioEffect::setupProcessing (setup);
}

//------------------------------------------------------------------------
tresult PLUGIN_API Processor::canProcessSampleSize (int32 symbolicSampleSize)
{
	return (symbolicSampleSize == kSample32 || symbolicSampleSize == kSample64) ? kResultTrue : kResultFalse;
}

//------------------------------------------------------------------------
tresult PLUGIN_API Processor::setBusArrangements (SpeakerArrangement* inputs, int32 numIns,
                                                  SpeakerArrangement* outputs, int32 numOuts)
{
	// Stereo in, stereo out, and nothing else. This must match the one
	// SupportedNumChannels entry in resource/au-info.plist, or auval and
	// the AU will disagree with the VST3.
	if (numIns == 1 && numOuts == 1 && inputs[0] == SpeakerArr::kStereo && outputs[0] == SpeakerArr::kStereo)
		return AudioEffect::setBusArrangements (inputs, numIns, outputs, numOuts);
	return kResultFalse;
}

//------------------------------------------------------------------------
uint32 PLUGIN_API Processor::getTailSamples ()
{
	return static_cast<uint32> (mSampleRate * mDsp.tailSeconds ());
}

//------------------------------------------------------------------------
void Processor::pushAllToDsp ()
{
	for (ParamID id = 0; id < kNumParams; ++id)
		mDsp.setNormalized (id, mParams[id]);
	mDsp.setBypass (mBypass);
}

//------------------------------------------------------------------------
// A factory preset, applied here as well as in the controller: the
// controller only updates what the host displays (it calls no performEdit
// for the other parameters), so the processor must make the sound itself
// from the same table.
//------------------------------------------------------------------------
void Processor::applyPreset (int index)
{
	double values[kNumParams];
	if (! factoryPresetValues (index, values))
		return;
	mProgram = index;
	for (ParamID id = 0; id < kNumParams; ++id)
		mParams[id] = values[id];
	// A 30 ms crossfade to a second Dsp, not a glide of every parameter -
	// see Engine in VocalProcessorDsp.h.
	mDsp.changePreset (values);
}

//------------------------------------------------------------------------
// The value at the END of each block's queue is the target, and the DSP
// glides to it at control rate. A preset change is applied FIRST, so a
// parameter moved in the same block lands on top of the preset rather
// than under it.
//------------------------------------------------------------------------
void Processor::applyParameterChanges (IParameterChanges* changes)
{
	if (changes == nullptr)
		return;

	const int32 count = changes->getParameterCount ();
	for (int pass = 0; pass < 2; ++pass)
	{
		for (int32 i = 0; i < count; ++i)
		{
			IParamValueQueue* queue = changes->getParameterData (i);
			if (queue == nullptr)
				continue;
			const int32 points = queue->getPointCount ();
			if (points <= 0)
				continue;

			int32 offset = 0;
			ParamValue value = 0.0;
			if (queue->getPoint (points - 1, offset, value) != kResultTrue)
				continue;

			const ParamID id = queue->getParameterId ();
			if (pass == 0)
			{
				// An echo of a preset the panel's message has just
				// applied is dropped, or the crossfade runs twice.
				if (id == kProgram)
				{
					const int index = presetIndexFromNormalized (value);
					if (! mPresetHandoff.isEcho (index))
						applyPreset (index);
				}
				continue;
			}

			// RANGE-CHECK: kBypass is 1000 and kProgram 1001, both far
			// past the end of the table.
			if (id == kBypass)
			{
				mBypass = value >= 0.5;
				mDsp.setBypass (mBypass);
			}
			else if (id < kNumParams)
			{
				mParams[id] = value;
				mDsp.setNormalized (id, value);
			}
		}
	}
}

//------------------------------------------------------------------------
tresult PLUGIN_API Processor::process (ProcessData& data)
{
	// Flush-to-zero for this call only; the host's FPU mode comes back on
	// return.
	ScopedFlushDenormals noDenormals;

	// A preset picked on the panel (the message route - PresetHandoff.h),
	// before this block's changes so a knob moved with it lands on top.
	const int picked = mPresetHandoff.take (static_cast<int> (mSampleRate));
	if (picked >= 0)
		applyPreset (picked);

	applyParameterChanges (data.inputParameterChanges);

	// A new speaker IR from the UI thread: take it by pointer.
	if (IrKernel* k = mIrPending.exchange (nullptr))
	{
		mDsp.setIr (k->empty () ? nullptr : k);
		mIrAudioGeneration = k->generation;
	}

	// numSamples == 0 is a parameter-only block (a "flush"); there is
	// nothing more to do.
	if (data.numSamples <= 0 || data.numOutputs <= 0 || data.outputs == nullptr)
		return kResultOk;

	const int32 frames = data.numSamples;
	mPresetHandoff.advance (frames);
	AudioBusBuffers& outBus = data.outputs[0];
	const int32 outChannels = std::min<int32> (outBus.numChannels, 2);
	const int32 inChannels =
		(data.numInputs > 0 && data.inputs != nullptr) ? std::min<int32> (data.inputs[0].numChannels, 2) : 0;
	if (outChannels <= 0)
		return kResultOk;

	if (data.symbolicSampleSize == kSample32)
	{
		const float* in[2] = { nullptr, nullptr };
		for (int32 c = 0; c < inChannels; ++c)
			in[c] = data.inputs[0].channelBuffers32[c];
		float* out[2] = { nullptr, nullptr };
		for (int32 c = 0; c < outChannels; ++c)
			out[c] = outBus.channelBuffers32[c];
		mDsp.process (inChannels > 0 ? in : nullptr, inChannels, out, outChannels, frames);
	}
	else
	{
		const std::size_t need = static_cast<std::size_t> (frames);
		const float* in[2] = { nullptr, nullptr };
		float* out[2] = { nullptr, nullptr };
		for (int c = 0; c < 2; ++c)
		{
			// Only if a host breaks its own maxSamplesPerBlock promise.
			if (mScratchIn[c].size () < need)
				mScratchIn[c].resize (need);
			if (mScratchOut[c].size () < need)
				mScratchOut[c].resize (need);
		}
		for (int32 c = 0; c < inChannels; ++c)
		{
			const double* src = data.inputs[0].channelBuffers64[c];
			for (int32 f = 0; f < frames; ++f)
				mScratchIn[c][static_cast<std::size_t> (f)] = static_cast<float> (src[f]);
			in[c] = mScratchIn[c].data ();
		}
		for (int32 c = 0; c < outChannels; ++c)
			out[c] = mScratchOut[c].data ();

		mDsp.process (inChannels > 0 ? in : nullptr, inChannels, out, outChannels, frames);

		for (int32 c = 0; c < outChannels; ++c)
		{
			double* dst = outBus.channelBuffers64[c];
			for (int32 f = 0; f < frames; ++f)
				dst[f] = mScratchOut[c][static_cast<std::size_t> (f)];
		}
	}

	// Once both patches have switched, every older kernel may be freed.
	if (mDsp.irSettled ())
		mIrAck.store (mIrAudioGeneration);

	// The noise layer makes sound from silence, so never claim silence.
	outBus.silenceFlags = 0;
	return kResultOk;
}

//------------------------------------------------------------------------
tresult PLUGIN_API Processor::setState (IBStream* state)
{
	if (state == nullptr)
		return kResultFalse;

	IBStreamer streamer (state, kLittleEndian);

	int32 version = 0, count = 0;
	if (! streamer.readInt32 (version) || version < 1 || version > kStateVersion)
		return kResultFalse;
	if (! streamer.readInt32 (count) || count < 0 || count > static_cast<int32> (kNumParams))
		return kResultFalse;

	// Defaults first, so a short stream cannot inherit what came before.
	double values[kNumParams];
	for (ParamID id = 0; id < kNumParams; ++id)
		values[id] = kParams[id].defaultNormalized ();
	for (int32 i = 0; i < count; ++i)
	{
		double v = 0.0;
		if (! streamer.readDouble (v))
			return kResultFalse;
		values[i] = std::isfinite (v) ? std::min (1.0, std::max (0.0, v)) : values[i];
	}

	int32 bypass = 0, program = 0;
	if (! streamer.readInt32 (bypass))
		bypass = 0;
	if (! streamer.readInt32 (program))
		program = 0;
	IrSource ir;
	int32 irBytes = 0;
	if (streamer.readInt32 (irBytes) && irBytes > 0 && irBytes <= (64 << 20))
	{
		std::vector<std::uint8_t> bytes (static_cast<std::size_t> (irBytes));
		if (streamer.readRaw (bytes.data (), irBytes) == irBytes)
			deserialiseIr (bytes.data (), bytes.size (), ir);
	}
	setIrSource (std::move (ir));

	std::memcpy (mParams, values, sizeof (mParams));
	mBypass = bypass != 0;
	mProgram = std::max (0, std::min (factoryPresetCount () - 1, static_cast<int> (program)));
	pushAllToDsp ();
	return kResultOk;
}

//------------------------------------------------------------------------
// The controller asking which preset is playing - see VocalProcessorIDs.h.
//------------------------------------------------------------------------
tresult PLUGIN_API Processor::notify (IMessage* message)
{
	if (message == nullptr)
		return kInvalidArgument;
	if (std::strcmp (message->getMessageID (), kProgramRequestMessage) == 0)
	{
		if (auto* reply = allocateMessage ())
		{
			FReleaser releaser (reply);
			reply->setMessageID (kProgramMessage);
			reply->getAttributes ()->setInt (kProgramAttribute, mProgram.load ());
			sendMessage (reply);
		}
		return kResultOk;
	}
	if (std::strcmp (message->getMessageID (), kPresetPickMessage) == 0)
	{
		int64 index = -1;
		if (message->getAttributes ()->getInt (kProgramAttribute, index) != kResultOk
		    || index < 0 || index >= factoryPresetCount ())
			return kResultFalse;
		std::lock_guard<std::mutex> lock (mIrMutex);   // guards mProcessing
		if (mProcessing)
			mPresetHandoff.request (static_cast<int> (index));   // process() takes it
		else
			applyPreset (static_cast<int> (index));   // no audio thread to race
		return kResultOk;
	}
	if (std::strcmp (message->getMessageID (), kIrMessage) == 0)
	{
		const void* data = nullptr;
		uint32 size = 0;
		IrSource ir;
		if (message->getAttributes ()->getBinary (kIrAttribute, data, size) == kResultOk && size > 0)
			if (! deserialiseIr (static_cast<const std::uint8_t*> (data), size, ir))
				return kResultFalse;
		setIrSource (std::move (ir));
		return kResultOk;
	}
	return AudioEffect::notify (message);
}

//------------------------------------------------------------------------
tresult PLUGIN_API Processor::getState (IBStream* state)
{
	if (state == nullptr)
		return kResultFalse;

	IBStreamer streamer (state, kLittleEndian);
	streamer.writeInt32 (kStateVersion);
	streamer.writeInt32 (static_cast<int32> (kNumParams));
	for (ParamID id = 0; id < kNumParams; ++id)
		streamer.writeDouble (mParams[id]);
	streamer.writeInt32 (mBypass ? 1 : 0);
	streamer.writeInt32 (mProgram.load ());
	std::vector<std::uint8_t> ir;
	{
		std::lock_guard<std::mutex> lock (mIrMutex);
		ir = serialiseIr (mIrSource);
	}
	streamer.writeInt32 (static_cast<int32> (ir.size ()));
	if (! ir.empty ())
		streamer.writeRaw (ir.data (), static_cast<int32> (ir.size ()));
	return kResultOk;
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
