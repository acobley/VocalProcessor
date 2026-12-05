//------------------------------------------------------------------------
// VocalProcessor - the editor: the black panel
//
// After R2Synth's Polivoks-style panel, in Andy's 70s sci-fi lettering.
// The layout is data, in VocalProcessorLayout.h; the views are in
// VocalProcessorPanelViews.h. Every control's tag is its ParamID, and a
// timer brings the panel along when the host, automation or a preset
// moves a parameter.
//
// AN AU BUILT FROM THIS TEMPLATE MUST HAVE AN EDITOR. Steinberg's AU
// wrapper always advertises a Cocoa view; when createView() returns null
// its failure path does `[self dealloc]` on a half-built NSView and the
// HOST crashes (AUView::ObjCClass::initWithEditController -> dealloc,
// EXC_BAD_ACCESS - SimpleDaw, 26 Nov 2026, before this editor existed).
//------------------------------------------------------------------------

#pragma once

#include "VocalProcessorParams.h"
#include "public.sdk/source/vst/vstguieditor.h"
#include "vstgui/vstgui.h"

#include <complex>
#include <string>
#include <vector>

namespace VocalProcessor {

class Controller;

namespace Panel {
class Scope;
class PresetDisplay;
class IrPanel;
}

//------------------------------------------------------------------------
class Editor : public Steinberg::Vst::VSTGUIEditor, public VSTGUI::IControlListener
{
public:
	explicit Editor (Controller* controller);

	bool PLUGIN_API open (void* parent, const VSTGUI::PlatformType& platformType) SMTG_OVERRIDE;
	void PLUGIN_API close () SMTG_OVERRIDE;

	void valueChanged (VSTGUI::CControl* control) SMTG_OVERRIDE;
	void controlBeginEdit (VSTGUI::CControl* control) SMTG_OVERRIDE;
	void controlEndEdit (VSTGUI::CControl* control) SMTG_OVERRIDE;

	/** Build every view into `target` without opening it - open() calls
	    this, and so can a tool that renders the panel to a picture. */
	void buildViews (VSTGUI::CFrame* target);

private:
	void refresh ();
	void updateResponse ();
	void chooseIr ();
	void updateIrPanel ();

	Controller* mController;
	std::vector<VSTGUI::CControl*> mControls;
	Panel::Scope* mScope = nullptr;
	Panel::PresetDisplay* mPreset = nullptr;
	Panel::IrPanel* mIrPanel = nullptr;
	int mIrRevision = -1;
	std::vector<std::complex<double>> mIrResponse;   // at the screen's points
	double mShown[kNumParams];
	bool mResponseValid = false;
	VSTGUI::SharedPointer<VSTGUI::CVSTGUITimer> mTimer;
};

//------------------------------------------------------------------------
} // namespace VocalProcessor
