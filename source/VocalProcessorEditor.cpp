//------------------------------------------------------------------------
// VocalProcessor - the editor: the black panel
//------------------------------------------------------------------------

#include "VocalProcessorEditor.h"
#include "VocalProcessorController.h"
#include "VocalProcessorDsp.h"
#include "VocalProcessorLayout.h"
#include "VocalProcessorPanelViews.h"
#include "VocalProcessorPresets.h"

#include "pluginterfaces/base/ustring.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace VSTGUI;

namespace VocalProcessor {

namespace {

constexpr uint32_t kTimerMs = 60;

/** The response screen is drawn at a nominal rate: the controller is not
    told the host's, and below 20 kHz the picture barely differs. */
constexpr double kDisplayRate = 48000.0;

CRect toCRect (const Layout::Rect& r)
{
	return CRect (r.left, r.top, r.right, r.bottom);
}

} // namespace

//------------------------------------------------------------------------
Editor::Editor (Controller* controller)
: VSTGUIEditor (controller)
, mController (controller)
{
	ViewRect r (0, 0, Layout::kEditorWidth, Layout::kEditorHeight);
	setRect (r);
	for (double& v : mShown)
		v = -1.0;
}

//------------------------------------------------------------------------
bool PLUGIN_API Editor::open (void* parent, const PlatformType& platformType)
{
	if (frame != nullptr)
		return false;
	buildViews (new CFrame (CRect (0, 0, Layout::kEditorWidth, Layout::kEditorHeight), this));
	mTimer = makeOwned<CVSTGUITimer> ([this] (CVSTGUITimer*) { refresh (); }, kTimerMs, true);
	frame->open (parent, platformType);
	return true;
}

//------------------------------------------------------------------------
void PLUGIN_API Editor::close ()
{
	mTimer = nullptr;
	mControls.clear ();
	mScope = nullptr;
	mPreset = nullptr;
	mResponseValid = false;
	if (frame != nullptr)
	{
		frame->forget ();
		frame = nullptr;
	}
}

//------------------------------------------------------------------------
void Editor::buildViews (CFrame* target)
{
	using namespace Layout;
	frame = target;
	frame->setBackgroundColor (Panel::Palette::kGround);
	frame->addView (new Panel::Backdrop (CRect (0, 0, kEditorWidth, kEditorHeight)));

	// The preset selector in the header.
	{
		mPreset = new Panel::PresetDisplay (toCRect (presetRect ()), this, static_cast<int32_t> (kProgram));
		std::vector<std::string> names;
		for (int i = 0; i < factoryPresetCount (); ++i)
			names.push_back (factoryPresetName (i));
		mPreset->setNames (names);
		mControls.push_back (mPreset);
		frame->addView (mPreset);
	}

	// The response screen.
	{
		mScope = new Panel::Scope (toCRect (responseScreen ()));
		mScope->setCaption ("RESPONSE AT THE KNOBS");
		mScope->setLegend ("20 HZ", "20 KHZ");
		mScope->setReference ((0.0 - kResponseBottomDb) / (kResponseTopDb - kResponseBottomDb));
		frame->addView (mScope);
	}

	Controller* controller = mController;
	for (const Control& c : kControls)
	{
		const CRect r = toCRect (controlRect (c));
		const int32_t tag = static_cast<int32_t> (c.id);
		CControl* control = nullptr;
		if (c.kind == Kind::Knob)
		{
			auto* knob = new Panel::Knob (r, this, tag, kKnobDiameter, c.bipolar);
			knob->setLabel (c.label);
			const ParamID id = c.id;
			// The reading is the host's own text for the value, from the
			// same table - the panel and the host cannot disagree.
			knob->setFormatter ([controller, id] (float value) {
				String128 text {};
				controller->getParamStringByValue (id, value, text);
				char ascii[128];
				UString (text, 128).toAscii (ascii, sizeof ascii);
				return std::string (ascii);
			});
			knob->setDefaultValue (static_cast<float> (paramDef (c.id).defaultNormalized ()));
			control = knob;
		}
		else
		{
			CRect wide (r);
			wide.left -= Panel::RotarySwitch::kOverhang;
			wide.right += Panel::RotarySwitch::kOverhang;
			auto* sw = new Panel::RotarySwitch (wide, this, tag, c);
			std::vector<std::string> names;
			for (int i = 0; i < positionsOf (c); ++i)
				names.push_back (c.names ? c.names[i] : paramDef (c.id).names[i]);
			sw->setNames (names);
			sw->setLabel (c.label);
			control = sw;
		}
		mControls.push_back (control);
		frame->addView (control);
	}

	refresh ();
}

//------------------------------------------------------------------------
void Editor::updateResponse ()
{
	using namespace Layout;
	if (mScope == nullptr || mController == nullptr)
		return;

	double internal[kNumParams];
	for (ParamID id = 0; id < kNumParams; ++id)
		internal[id] = kParams[id].toInternal (mController->getParamNormalized (id));

	double freqs[kResponsePoints], db[kResponsePoints];
	for (int i = 0; i < kResponsePoints; ++i)
		freqs[i] = kResponseMinHz * std::pow (kResponseMaxHz / kResponseMinHz, static_cast<double> (i) / (kResponsePoints - 1));
	chainResponse (internal, kDisplayRate, freqs, kResponsePoints, db);

	std::vector<float> curve (kResponsePoints);
	double peak = -1000.0;
	double peakHz = 1000.0;
	for (int i = 0; i < kResponsePoints; ++i)
	{
		curve[static_cast<size_t> (i)] = static_cast<float> ((db[i] - kResponseBottomDb) / (kResponseTopDb - kResponseBottomDb));
		if (db[i] > peak)
		{
			peak = db[i];
			peakHz = freqs[i];
		}
	}
	mScope->setCurve (curve);

	char text[64];
	if (peakHz >= 1000.0)
		std::snprintf (text, sizeof text, "PEAK %+.1f DB AT %.1f KHZ", peak, peakHz / 1000.0);
	else
		std::snprintf (text, sizeof text, "PEAK %+.1f DB AT %.0f HZ", peak, peakHz);
	mScope->setAnnotation (text);
}

//------------------------------------------------------------------------
// Bring every control to the controller's value; redraw the screen when a
// value it depends on moved; mark the preset as edited.
//------------------------------------------------------------------------
void Editor::refresh ()
{
	if (mController == nullptr)
		return;

	// The preset the processor is playing, in case automation moved it
	// without the host telling the controller. The answer lands before a
	// later tick reads the values below.
	mController->requestProgram ();

	for (CControl* control : mControls)
	{
		if (control->isEditing ())
			continue;
		const float v = static_cast<float> (mController->getParamNormalized (static_cast<ParamID> (control->getTag ())));
		if (std::fabs (control->getValueNormalized () - v) > 1e-6f)
		{
			control->setValueNormalized (v);
			control->invalid ();
		}
	}

	bool changed = ! mResponseValid;
	for (ParamID id = 0; id < kNumParams; ++id)
	{
		const double v = mController->getParamNormalized (id);
		if (v != mShown[id])
		{
			mShown[id] = v;
			changed = true;
		}
	}
	if (changed)
	{
		updateResponse ();
		mResponseValid = true;

		if (mPreset != nullptr)
		{
			double preset[kNumParams];
			bool edited = false;
			if (factoryPresetValues (mPreset->currentIndex (), preset))
				for (ParamID id = 0; id < kNumParams && ! edited; ++id)
					edited = std::fabs (preset[id] - mShown[id]) > 1e-4;
			mPreset->setModified (edited);
		}
	}
}

//------------------------------------------------------------------------
void Editor::valueChanged (CControl* control)
{
	if (mController == nullptr || control == nullptr)
		return;
	const ParamID tag = static_cast<ParamID> (control->getTag ());
	const ParamValue value = control->getValueNormalized ();
	mController->setParamNormalized (tag, value);
	mController->performEdit (tag, value);
}

void Editor::controlBeginEdit (CControl* control)
{
	if (mController != nullptr && control != nullptr)
		mController->beginEdit (static_cast<ParamID> (control->getTag ()));
}

void Editor::controlEndEdit (CControl* control)
{
	if (mController != nullptr && control != nullptr)
		mController->endEdit (static_cast<ParamID> (control->getTag ()));
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
