//------------------------------------------------------------------------
// VocalProcessor - edit controller implementation
//------------------------------------------------------------------------

#include "VocalProcessorController.h"
#include "VocalProcessorEditor.h"
#include "VocalProcessorIDs.h"
#include "VocalProcessorPresets.h"

#include "base/source/fstreamer.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivsthostapplication.h"
#include "public.sdk/source/vst/vstparameters.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace VocalProcessor {

namespace {

constexpr int32 kStateVersion = 1;   // must match VocalProcessorProcessor.cpp

//------------------------------------------------------------------------
/** A parameter that asks the table for everything: the taper (most of
    these are logarithmic, which RangeParameter cannot express), the
    display text and the parsing of what the user types.

    NEVER pass a null title or units to a Parameter: the constructor hands
    both to UString::assign, which reads src[0] with no null check, and
    the crash surfaces as the VALIDATOR segfaulting during the post-build
    step. The table's strings are never null, and the units passed here
    are "" because the unit goes into the value text instead - otherwise
    an "Off" low cut reads "Off Hz". */
class TableParameter : public Parameter
{
public:
	explicit TableParameter (const ParamDef& def)
	: Parameter (USTRING (def.title), def.id, USTRING (""), def.defaultNormalized (),
	             def.stepCount,
	             ParameterInfo::kCanAutomate | (def.names != nullptr ? ParameterInfo::kIsList : 0))
	, mDef (def)
	{
	}

	void toString (ParamValue valueNormalized, String128 string) const SMTG_OVERRIDE
	{
		char text[64];
		formatValue (mDef, valueNormalized, text, sizeof text);

		const bool isWord = (mDef.names != nullptr)
		                    || (mDef.offText != nullptr && std::strcmp (text, mDef.offText) == 0);
		if (! isWord && mDef.units[0] != '\0')
		{
			const std::size_t len = std::strlen (text);
			std::snprintf (text + len, sizeof text - len, " %s", mDef.units);
		}
		UString (string, 128).fromAscii (text);
	}

	bool fromString (const TChar* string, ParamValue& valueNormalized) const SMTG_OVERRIDE
	{
		char text[128];
		UString (const_cast<TChar*> (string), 128).toAscii (text, sizeof text);
		return parseValue (mDef, text, valueNormalized);
	}

	ParamValue toPlain (ParamValue valueNormalized) const SMTG_OVERRIDE
	{
		return mDef.toPlain (valueNormalized);
	}

	ParamValue toNormalized (ParamValue plainValue) const SMTG_OVERRIDE
	{
		return mDef.toNormalized (plainValue);
	}

private:
	const ParamDef& mDef;
};

} // namespace

//------------------------------------------------------------------------
tresult PLUGIN_API Controller::initialize (FUnknown* context)
{
	const tresult result = EditControllerEx1::initialize (context);
	if (result != kResultOk)
		return result;

	// What the host calls itself, for the About box. Under the Audio Unit
	// wrapper this is the wrapper's own name - see AboutInfo.h.
	if (FUnknownPtr<IHostApplication> host (context); host)
	{
		String128 name = {};
		if (host->getName (name) == kResultOk)
		{
			char ascii[128];
			UString (name, 128).toAscii (ascii, sizeof ascii);
			mHostName = ascii;
		}
	}

	for (ParamID id = 0; id < kNumParams; ++id)
		parameters.addParameter (new TableParameter (kParams[id]));

	parameters.addParameter (STR16 ("Bypass"), STR16 (""), 1, 0.0,
	                         ParameterInfo::kCanAutomate | ParameterInfo::kIsBypass, kBypass);

	// The factory presets. The root unit names the program list, and the
	// program-change parameter lives in the root unit: that pairing is
	// what Steinberg's AU wrapper looks for when it builds the AU's
	// factory preset list (auwrapper.mm, Initialize).
	//
	// ProgramList::getParameter() is NOT used: it builds its parameter
	// with null units, the crash described above.
	UString128 rootName ("Root");
	addUnit (new Unit (rootName, kRootUnitId, kNoParentUnitId, kPresetListId));

	UString128 listName ("Factory Presets");
	auto* list = new ProgramList (listName, kPresetListId, kRootUnitId);
	auto* selector = new StringListParameter (STR16 ("Preset"), kProgram, STR16 (""),
	                                          ParameterInfo::kCanAutomate | ParameterInfo::kIsList
	                                              | ParameterInfo::kIsProgramChange,
	                                          kRootUnitId);
	for (int i = 0; i < factoryPresetCount (); ++i)
	{
		UString128 name (factoryPresetName (i));
		list->addProgram (name);
		selector->appendString (name);
	}
	addProgramList (list);
	// The strings exist before this: a StringListParameter takes its step
	// count from how many it holds.
	selector->setNormalized (0.0);
	parameters.addParameter (selector);

	return kResultOk;
}

//------------------------------------------------------------------------
IPlugView* PLUGIN_API Controller::createView (FIDString name)
{
	if (name != nullptr && FIDStringsEqual (name, ViewType::kEditor))
		return new Editor (this);
	return nullptr;
}

//------------------------------------------------------------------------
void Controller::showPreset (int index)
{
	double values[kNumParams];
	if (! factoryPresetValues (index, values))
		return;
	for (ParamID id = 0; id < kNumParams; ++id)
		EditControllerEx1::setParamNormalized (id, values[id]);
	if (componentHandler != nullptr)
		componentHandler->restartComponent (kParamValuesChanged);
}

//------------------------------------------------------------------------
// The host (or the AU wrapper's NewFactoryPresetSet) choosing a preset.
// The processor receives the same program change and applies the preset
// to the sound; this only brings the displayed values along.
//------------------------------------------------------------------------
tresult PLUGIN_API Controller::setParamNormalized (ParamID tag, ParamValue value)
{
	const tresult result = EditControllerEx1::setParamNormalized (tag, value);
	if (tag == kProgram && ! mRestoring && result == kResultOk)
		showPreset (presetIndexFromNormalized (value));
	return result;
}

//------------------------------------------------------------------------
// Following the processor's preset - see VocalProcessorIDs.h.
//------------------------------------------------------------------------
void Controller::requestProgram ()
{
	if (auto* message = allocateMessage ())
	{
		FReleaser releaser (message);
		message->setMessageID (kProgramRequestMessage);
		sendMessage (message);
	}
}

void Controller::sendPresetPick (int index)
{
	if (auto* message = allocateMessage ())
	{
		FReleaser releaser (message);
		message->setMessageID (kPresetPickMessage);
		message->getAttributes ()->setInt (kProgramAttribute, index);
		sendMessage (message);
	}
}

tresult PLUGIN_API Controller::notify (IMessage* message)
{
	if (message == nullptr)
		return kInvalidArgument;
	if (std::strcmp (message->getMessageID (), kAudioSettingsMessage) == 0)
	{
		IAttributeList* attrs = message->getAttributes ();
		double sampleRate = 0.0;
		if (attrs && attrs->getFloat (kSampleRateAttribute, sampleRate) == kResultOk && sampleRate > 1000.0)
		{
			About::AudioSettings a;
			a.known      = true;
			a.sampleRate = sampleRate;
			int64 v = 0;
			if (attrs->getInt (kMaxBlockAttribute, v) == kResultOk)    a.maxBlock = static_cast<int> (v);
			if (attrs->getInt (kSampleBitsAttribute, v) == kResultOk)  a.sampleBits = static_cast<int> (v);
			if (attrs->getInt (kProcessModeAttribute, v) == kResultOk) a.processMode = static_cast<int> (v);
			if (attrs->getInt (kChannelsAttribute, v) == kResultOk)    a.channels = static_cast<int> (v);
			mAudio = a;
			++mAudioGeneration;
		}
		return kResultOk;
	}
	if (std::strcmp (message->getMessageID (), kProgramMessage) == 0)
	{
		int64 index = -1;
		if (message->getAttributes ()->getInt (kProgramAttribute, index) != kResultOk
		    || index < 0 || index >= factoryPresetCount ())
			return kResultFalse;
		const int now = static_cast<int> (index);
		// Only an answer that CHANGED moves the panel: one that differs
		// from the panel because the user has just picked another preset
		// is the processor not having caught up yet.
		const bool moved = now != mLastReportedProgram;
		mLastReportedProgram = now;
		if (moved && presetIndexFromNormalized (getParamNormalized (kProgram)) != now)
		{
			// The value and the knobs, not an edit: nothing goes back to
			// the host, so automation is not written over.
			EditControllerEx1::setParamNormalized (kProgram, presetNormalizedFromIndex (now));
			showPreset (now);
		}
		return kResultOk;
	}
	return EditControllerEx1::notify (message);
}

//------------------------------------------------------------------------
// The speaker IR - see VocalProcessorIDs.h.
//------------------------------------------------------------------------
void Controller::loadIr (const IrSource& ir)
{
	mIrSource = ir;
	mIrError.clear ();
	++mIrRevision;
	sendIr ();
	setParameterFromUi (kSpeakerType, kParams[kSpeakerType].toNormalized (kSpeakerIr));
	if (getParamNormalized (kSpeakerAmount) <= 0.0)
		setParameterFromUi (kSpeakerAmount, 1.0);
	// The IR is not a parameter, so nothing above may have changed: tell
	// the host the project has.
	if (auto handler = FUnknownPtr<IComponentHandler2> (componentHandler))
		handler->setDirty (true);
}

void Controller::sendIr ()
{
	if (auto* message = allocateMessage ())
	{
		FReleaser releaser (message);
		message->setMessageID (kIrMessage);
		const std::vector<std::uint8_t> bytes = serialiseIr (mIrSource);
		message->getAttributes ()->setBinary (kIrAttribute, bytes.data (), static_cast<uint32> (bytes.size ()));
		sendMessage (message);
	}
}

void Controller::setParameterFromUi (ParamID id, double normalized)
{
	beginEdit (id);
	EditControllerEx1::setParamNormalized (id, normalized);
	performEdit (id, normalized);
	endEdit (id);
}

//------------------------------------------------------------------------
// The processor's state, read with exactly the processor's layout. A
// short stream leaves what it does not mention at the default.
//------------------------------------------------------------------------
tresult PLUGIN_API Controller::setComponentState (IBStream* state)
{
	if (state == nullptr)
		return kResultFalse;

	IBStreamer streamer (state, kLittleEndian);
	int32 version = 0, count = 0;
	if (! streamer.readInt32 (version) || version < 1 || version > kStateVersion)
		return kResultFalse;
	if (! streamer.readInt32 (count) || count < 0 || count > static_cast<int32> (kNumParams))
		return kResultFalse;

	double values[kNumParams];
	for (ParamID id = 0; id < kNumParams; ++id)
		values[id] = kParams[id].defaultNormalized ();
	for (int32 i = 0; i < count; ++i)
	{
		double v = 0.0;
		if (! streamer.readDouble (v))
			return kResultFalse;
		if (std::isfinite (v))
			values[i] = std::min (1.0, std::max (0.0, v));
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
	mIrSource = std::move (ir);
	++mIrRevision;

	mRestoring = true;
	for (ParamID id = 0; id < kNumParams; ++id)
		EditControllerEx1::setParamNormalized (id, values[id]);
	EditControllerEx1::setParamNormalized (kBypass, bypass ? 1.0 : 0.0);
	// The preset NAME comes back, its values do not - the project's own
	// values above are what the user had, tweaks and all.
	EditControllerEx1::setParamNormalized (kProgram, presetNormalizedFromIndex (program));
	mRestoring = false;
	return kResultOk;
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
