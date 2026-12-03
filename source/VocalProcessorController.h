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
	Steinberg::tresult PLUGIN_API notify (Steinberg::Vst::IMessage* message) SMTG_OVERRIDE;

private:
	/** Show preset `index` on every parameter, without performEdit - the
	    processor applies the same preset from the same table itself. */
	void showPreset (int index);
	bool mRestoring = false;
	int mLastReportedProgram = -1;   // the processor's last answer
};

//------------------------------------------------------------------------
} // namespace VocalProcessor
