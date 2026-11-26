//------------------------------------------------------------------------
// VocalProcessor - a plain working editor
//
// WHY THIS EXISTS BEFORE THE REAL PANEL. Steinberg's AU wrapper always
// advertises a Cocoa view, and when the host asks for it the wrapper calls
// createView(); if that returns null, its failure path does
// `[self dealloc]` on a half-built NSView and the HOST crashes
// (AUView::ObjCClass::initWithEditController -> dealloc, EXC_BAD_ACCESS -
// seen in SimpleDaw on 26 Nov 2026). So an AU built from this template
// MUST have an editor, even a plain one. This is that: every parameter as
// a labelled slider or menu, grouped by block, plus the preset menu.
//
// Every control's tag is its ParamID. A timer brings the controls along
// when the host, automation or a preset moves a parameter.
//------------------------------------------------------------------------

#pragma once

#include "public.sdk/source/vst/vstguieditor.h"
#include "vstgui/vstgui.h"

#include <vector>

namespace VocalProcessor {

class Controller;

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

	static constexpr int kEditorWidth = 1240;   // not kWidth: that is a ParamID
	static constexpr int kEditorHeight = 530;

private:
	struct Row
	{
		VSTGUI::CControl* control = nullptr;   // slider or menu
		VSTGUI::CParamDisplay* display = nullptr;
		int menuCount = 0;                      // > 0 for a menu
	};

	void addGroup (VSTGUI::CFrame* frame, const char* title, std::initializer_list<int> ids, int column, int& y);
	void addRow (VSTGUI::CFrame* frame, int id, int x, int y);
	void refresh ();
	double toNormalized (const Row& row) const;
	void showNormalized (Row& row, double normalized);

	Controller* mController;
	std::vector<Row> mRows;
	VSTGUI::SharedPointer<VSTGUI::CVSTGUITimer> mTimer;
};

//------------------------------------------------------------------------
} // namespace VocalProcessor
