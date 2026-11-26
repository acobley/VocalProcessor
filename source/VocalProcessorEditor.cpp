//------------------------------------------------------------------------
// VocalProcessor - a plain working editor
//------------------------------------------------------------------------

#include "VocalProcessorEditor.h"
#include "VocalProcessorController.h"
#include "VocalProcessorParams.h"
#include "VocalProcessorPresets.h"

#include "pluginterfaces/base/ustring.h"

#include <cmath>
#include <string>

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace VSTGUI;

namespace VocalProcessor {

namespace {

const CColor kGround (28, 32, 38);
const CColor kPanel (40, 46, 54);
const CColor kInk (226, 231, 238);
const CColor kMuted (147, 161, 175);
const CColor kAccent (240, 160, 75);
const CColor kTrack (60, 68, 80);

constexpr int kTop = 44;
constexpr int kColumnWidth = 306;
constexpr int kMargin = 10;
constexpr int kRowH = 18;
constexpr int kHeadH = 22;
constexpr int kLabelW = 112;
constexpr int kSliderW = 108;
constexpr int kValueW = 76;
constexpr int kTimerMs = 80;

const char* const kOffOn[] = { "Off", "On" };

CTextLabel* makeLabel (const CRect& r, const char* text, const CColor& colour, CHoriTxtAlign align = kLeftText)
{
	auto* label = new CTextLabel (r, text);
	label->setBackColor (kTransparentCColor);
	label->setFrameColor (kTransparentCColor);
	label->setFontColor (colour);
	label->setHoriAlign (align);
	label->setFont (kNormalFontSmall);
	label->setStyle (CParamDisplay::kNoFrame);
	return label;
}

} // namespace

//------------------------------------------------------------------------
Editor::Editor (Controller* controller)
: VSTGUIEditor (controller)
, mController (controller)
{
	ViewRect r (0, 0, kEditorWidth, kEditorHeight);
	setRect (r);
}

//------------------------------------------------------------------------
bool PLUGIN_API Editor::open (void* parent, const PlatformType& platformType)
{
	if (frame != nullptr)
		return false;

	frame = new CFrame (CRect (0, 0, kEditorWidth, kEditorHeight), this);
	frame->setBackgroundColor (kGround);

	// Header: name, preset menu, bypass.
	auto* title = makeLabel (CRect (kMargin, 10, 300, 32), "VOCALPROCESSOR", kAccent);
	title->setFont (kNormalFontBig);
	frame->addView (title);

	frame->addView (makeLabel (CRect (330, 13, 380, 31), "Preset", kMuted));
	{
		auto* menu = new COptionMenu (CRect (384, 12, 600, 32), this, static_cast<int32_t> (kProgram));
		for (int i = 0; i < factoryPresetCount (); ++i)
			menu->addEntry (factoryPresetName (i));
		menu->setBackColor (kPanel);
		menu->setFrameColor (kTrack);
		menu->setFontColor (kInk);
		menu->setFont (kNormalFontSmall);
		Row row;
		row.control = menu;
		row.menuCount = factoryPresetCount ();
		mRows.push_back (row);
		frame->addView (menu);
	}
	frame->addView (makeLabel (CRect (630, 13, 690, 31), "Bypass", kMuted));
	{
		auto* menu = new COptionMenu (CRect (690, 12, 760, 32), this, static_cast<int32_t> (kBypass));
		menu->addEntry (kOffOn[0]);
		menu->addEntry (kOffOn[1]);
		menu->setBackColor (kPanel);
		menu->setFrameColor (kTrack);
		menu->setFontColor (kInk);
		menu->setFont (kNormalFontSmall);
		Row row;
		row.control = menu;
		row.menuCount = 2;
		mRows.push_back (row);
		frame->addView (menu);
	}
	frame->addView (makeLabel (CRect (780, 13, kEditorWidth - kMargin, 31),
	                           "Double-click a slider to reset it", kMuted, kRightText));

	int y = kTop;
	addGroup (frame, "INPUT + PRE-FILTER", { kInputGain, kLowCut, kLowCutSlope, kHighCut, kHighCutSlope,
	                                         kCornerResonance, kHonkFreq, kHonkGain, kHonkQ }, 0, y);
	addGroup (frame, "LEVELLER", { kThreshold, kRatio, kAttack, kRelease }, 0, y);
	addGroup (frame, "DRIVE", { kDrive, kCurve, kBias, kDriveSag, kDriveTilt }, 0, y);

	y = kTop;
	addGroup (frame, "MODULATOR", { kCarrierFreq, kModDepth, kAmRing, kCarrierShape, kFreqShift }, 1, y);
	addGroup (frame, "CODEC + VOCODER", { kCodecRate, kAntiAlias, kBits, kCompanding, kVocoderAmount,
	                                      kVocoderMode, kVocoderFrame, kVocoderOrder, kRobotPitch }, 1, y);
	addGroup (frame, "TRANSMISSION", { kFadeDepth, kFadeRate, kFadeSelectivity, kDropouts, kDropoutLength,
	                                   kDropoutFill, kWobbleDepth, kWobbleRate }, 1, y);

	y = kTop;
	addGroup (frame, "NOISE + SQUELCH", { kHissLevel, kHissColour, kHumLevel, kHumMains, kHumBuzz,
	                                      kCrackleDensity, kCrackleLevel, kWhistleLevel, kWhistleFreq,
	                                      kWhistleDrift, kWhistleKeying, kNoiseFollow, kSquelchTail,
	                                      kTailLevel, kBeepLevel, kBeepPitch, kBeepWhen }, 2, y);
	addGroup (frame, "POST-FILTER", { kPostLowCut, kPostHighCut }, 2, y);

	y = kTop;
	addGroup (frame, "SPEAKER", { kSpeakerAmount, kSpeakerSize, kSpeakerBox, kSpeakerModes, kHornLength,
	                              kHornFeedback, kRattle }, 3, y);
	addGroup (frame, "SPACE", { kEchoTime, kEchoFeedback, kEchoLevel, kRoom }, 3, y);
	addGroup (frame, "OUTPUT", { kWidth, kMix, kOutputTrim }, 3, y);

	refresh ();
	mTimer = makeOwned<CVSTGUITimer> ([this] (CVSTGUITimer*) { refresh (); }, kTimerMs, true);

	frame->open (parent, platformType);
	return true;
}

//------------------------------------------------------------------------
void PLUGIN_API Editor::close ()
{
	mTimer = nullptr;
	mRows.clear ();
	if (frame != nullptr)
	{
		frame->forget ();
		frame = nullptr;
	}
}

//------------------------------------------------------------------------
void Editor::addGroup (CFrame* target, const char* title, std::initializer_list<int> ids, int column, int& y)
{
	const int x = kMargin + column * kColumnWidth;
	auto* head = makeLabel (CRect (x, y, x + kColumnWidth - 12, y + kHeadH - 4), title, kAccent);
	target->addView (head);
	y += kHeadH;
	for (int id : ids)
	{
		addRow (target, id, x, y);
		y += kRowH;
	}
	y += 6;
}

//------------------------------------------------------------------------
void Editor::addRow (CFrame* target, int id, int x, int y)
{
	const ParamDef& def = paramDef (static_cast<ParamID> (id));
	target->addView (makeLabel (CRect (x, y, x + kLabelW, y + kRowH - 2), def.title, kInk));

	Row row;
	const int cx = x + kLabelW;
	if (def.names != nullptr)
	{
		auto* menu = new COptionMenu (CRect (cx, y + 1, cx + kSliderW + kValueW, y + kRowH - 2), this, id);
		for (int i = 0; i <= def.stepCount; ++i)
			menu->addEntry (def.names[i]);
		menu->setBackColor (kPanel);
		menu->setFrameColor (kTrack);
		menu->setFontColor (kInk);
		menu->setFont (kNormalFontSmall);
		row.control = menu;
		row.menuCount = def.stepCount + 1;
		target->addView (menu);
	}
	else
	{
		auto* slider = new CSlider (CRect (cx, y + 3, cx + kSliderW - 6, y + kRowH - 4), this, id,
		                            0, kSliderW - 6, nullptr, nullptr);
		slider->setDrawStyle (CSlider::kDrawBack | CSlider::kDrawFrame | CSlider::kDrawValue);
		slider->setBackColor (kTrack);
		slider->setFrameColor (kTrack);
		slider->setValueColor (kAccent);
		slider->setDefaultValue (static_cast<float> (def.defaultNormalized ()));
		row.control = slider;
		target->addView (slider);

		auto* display = new CParamDisplay (CRect (cx + kSliderW, y, cx + kSliderW + kValueW, y + kRowH - 2));
		display->setBackColor (kTransparentCColor);
		display->setFrameColor (kTransparentCColor);
		display->setFontColor (kMuted);
		display->setFont (kNormalFontSmall);
		display->setHoriAlign (kRightText);
		display->setStyle (CParamDisplay::kNoFrame);
		// The same text the host shows, from the same table.
		Controller* controller = mController;
		const ParamID tag = static_cast<ParamID> (id);
		display->setValueToStringFunction2 ([controller, tag] (float value, std::string& result, CParamDisplay*) {
			String128 text {};
			controller->getParamStringByValue (tag, value, text);
			char ascii[128];
			UString (text, 128).toAscii (ascii, sizeof ascii);
			result = ascii;
			return true;
		});
		row.display = display;
		target->addView (display);
	}
	mRows.push_back (row);
}

//------------------------------------------------------------------------
// A menu holds an index; a parameter holds index / (count - 1).
//------------------------------------------------------------------------
double Editor::toNormalized (const Row& row) const
{
	if (row.menuCount > 1)
		return static_cast<double> (row.control->getValue ()) / (row.menuCount - 1);
	return row.control->getValueNormalized ();
}

void Editor::showNormalized (Row& row, double normalized)
{
	if (row.menuCount > 1)
	{
		const int tag = row.control->getTag ();
		const int index = (tag == static_cast<int> (kProgram))
		                      ? presetIndexFromNormalized (normalized)
		                      : static_cast<int> (std::floor (normalized * (row.menuCount - 1) + 0.5));
		// The menu's own index, not getValue(): a fresh menu reads 0 but
		// shows nothing until it is set.
		auto* menu = static_cast<COptionMenu*> (row.control);
		if (menu->getCurrentIndex () != index)
		{
			row.control->setValue (static_cast<float> (index));
			row.control->invalid ();
		}
		return;
	}
	if (std::fabs (row.control->getValueNormalized () - normalized) > 1e-6)
	{
		row.control->setValueNormalized (static_cast<float> (normalized));
		row.control->invalid ();
	}
	if (row.display != nullptr && std::fabs (row.display->getValue () - normalized) > 1e-6)
	{
		row.display->setValue (static_cast<float> (normalized));
		row.display->invalid ();
	}
}

//------------------------------------------------------------------------
void Editor::refresh ()
{
	if (mController == nullptr)
		return;
	for (Row& row : mRows)
	{
		if (row.control->isEditing ())
			continue;
		showNormalized (row, mController->getParamNormalized (static_cast<ParamID> (row.control->getTag ())));
	}
}

//------------------------------------------------------------------------
void Editor::valueChanged (CControl* control)
{
	if (mController == nullptr || control == nullptr)
		return;
	for (Row& row : mRows)
	{
		if (row.control != control)
			continue;
		const ParamID tag = static_cast<ParamID> (control->getTag ());
		const double value = toNormalized (row);
		// A menu pick is a whole edit on its own; a slider is already
		// inside controlBeginEdit / controlEndEdit.
		const bool menu = row.menuCount > 1;
		if (menu)
			mController->beginEdit (tag);
		mController->setParamNormalized (tag, value);
		mController->performEdit (tag, value);
		if (menu)
			mController->endEdit (tag);
		if (row.display != nullptr)
		{
			row.display->setValue (static_cast<float> (value));
			row.display->invalid ();
		}
		return;
	}
}

void Editor::controlBeginEdit (CControl* control)
{
	if (mController != nullptr && control != nullptr && dynamic_cast<COptionMenu*> (control) == nullptr)
		mController->beginEdit (static_cast<ParamID> (control->getTag ()));
}

void Editor::controlEndEdit (CControl* control)
{
	if (mController != nullptr && control != nullptr && dynamic_cast<COptionMenu*> (control) == nullptr)
		mController->endEdit (static_cast<ParamID> (control->getTag ()));
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
