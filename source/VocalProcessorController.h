//------------------------------------------------------------------------
// VocalProcessor - edit controller
//
// The parameter list the host sees, the factory presets as a program
// list, and the state the host restores. No editor yet: the host's
// generic panel shows every parameter. The template's order of work is a
// silent, validating plug-in first, then the DSP block by block, then the
// panel - and the panel is the step still to come.
//------------------------------------------------------------------------

#pragma once

#include "AboutInfo.h"
#include "SpeakerIr.h"
#include "VocalProcessorParams.h"

#include "public.sdk/source/vst/vsteditcontroller.h"

namespace VocalProcessor {

//------------------------------------------------------------------------
class Controller : public Steinberg::Vst::EditControllerEx1
{
public:
	Controller () = default;
	~Controller () SMTG_OVERRIDE = default;

	static Steinberg::FUnknown* createInstance (void*)
	{
		return (Steinberg::Vst::IEditController*)new Controller;
	}

	Steinberg::tresult PLUGIN_API initialize (Steinberg::FUnknown* context) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setComponentState (Steinberg::IBStream* state) SMTG_OVERRIDE;
	Steinberg::tresult PLUGIN_API setParamNormalized (Steinberg::Vst::ParamID tag,
	                                                  Steinberg::Vst::ParamValue value) SMTG_OVERRIDE;

	/** Never returns null for kEditor: Steinberg's AU wrapper crashes the
	    HOST when it does (see VocalProcessorEditor.h). If editors are ever
	    tracked, remember that in editorDestroyed a dynamic_cast returns
	    null inside ~EditorView(), so compare upcast pointers. */
	Steinberg::IPlugView* PLUGIN_API createView (Steinberg::FIDString name) SMTG_OVERRIDE;

	/** Ask the processor which preset it is playing; the answer arrives at
	    notify(). Called on the editor's timer. */
	void requestProgram ();

	/** The panel picked this preset: tell the processor directly, as well
	    as through the kProgram edit (PresetHandoff.h). */
	void sendPresetPick (int index);
	Steinberg::tresult PLUGIN_API notify (Steinberg::Vst::IMessage* message) SMTG_OVERRIDE;

	/** A speaker IR the editor has read: to the processor, into the
	    session, and the speaker switched to it (Speaker Type to IR, and
	    Speaker Amount to 100 % if it was off, so the load is heard). */
	void loadIr (const IrSource& ir);
	const IrSource& irSource () const { return mIrSource; }
	/** Changes whenever the IR does, so the editor knows to redraw. */
	int irRevision () const { return mIrRevision; }
	/** Why the last file would not load ("" once one has). */
	void setIrError (const std::string& error) { mIrError = error; ++mIrRevision; }
	const std::string& irError () const { return mIrError; }

	/** For the About box: how the processor is being run, and what the
	    host calls itself. The editor polls, so audioGeneration () counts
	    the messages - a change means the box's rows are out of date. */
	const About::AudioSettings& getAudioSettings () const { return mAudio; }
	const std::string& getHostName () const { return mHostName; }
	int audioGeneration () const { return mAudioGeneration; }

private:
	About::AudioSettings mAudio;
	std::string mHostName;
	int mAudioGeneration = 0;

	void sendIr ();
	void setParameterFromUi (Steinberg::Vst::ParamID id, double normalized);
	IrSource mIrSource;
	std::string mIrError;
	int mIrRevision = 0;

	/** Show preset `index` on every parameter, without performEdit - the
	    processor applies the same preset from the same table itself. */
	void showPreset (int index);
	bool mRestoring = false;
	int mLastReportedProgram = -1;   // the processor's last answer
};

//------------------------------------------------------------------------
} // namespace VocalProcessor
